// Runs the Tidal / YouTube Music sources and the dashboard without the game.
//
//   desktop_probe [--source tidal|ytmusic|app] [--target app.exe|*]
//                 [--seconds N] [--controls] [--serve] [--port N] [--wav out.wav]
//                 [--dataout N] [--fake] [--mod-dir path] [--keep]
//
// Settings and logs go to --mod-dir (default: a "mod" folder beside the exe).
// They start from defaults unless --keep is given. A session marker is kept
// there as in the mod: a run that is killed makes the next --keep run start in
// safe mode.
//
// --fake replaces the Tidal source with a scripted player, so the transport
// buttons can be tested without touching any real app.
//
// --dataout listens for Forza Data Out packets on 127.0.0.1:N for Car Audio.
// The camera controls are not read: they only count in the game's own window.
//
// A simulated sink stands in for the game's mixer: it drains audio in real
// time and reports level, latency and underruns. Nothing is played back.
// --serve exposes the dashboard, on 127.0.0.1 unless LAN access is switched on.
// --controls sends pause, play, next and previous to the target app.

#include "../src/bridge_state.h"
#include "../src/forza_dataout.h"
#include "../src/safety.h"
#include "version_generated.h"
#include "../src/log_file.h"
#include "../src/options.h"
#include "../src/rattle_controller.h"
#include "../src/server.h"
#include "../src/source_manager.h"
#include "../src/tidal_source.h"
#include "../src/transport_sources.h"
#include "fake_source.h"

#include <Windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

namespace {

constexpr double kBytesPerSecond = 44100.0 * 4;

class MeterSink {
public:
    bool feed(const int16_t* samples, size_t frames, float gain) {
        std::lock_guard lock(mtx_);
        drain_locked();
        level_ += static_cast<double>(frames * 4);
        peak_buffered_ = std::max(peak_buffered_, level_);
        frames_ += frames;
        for (size_t i = 0; i < frames * 2; ++i) {
            const double v = samples[i] * gain / 32768.0;
            peak_ = std::max(peak_, std::fabs(v));
            square_sum_ += v * v;
        }
        samples_ += frames * 2;
        if (record_) pcm_.insert(pcm_.end(), samples, samples + frames * 2);
        return true;
    }

    size_t buffered() {
        std::lock_guard lock(mtx_);
        drain_locked();
        return static_cast<size_t>(level_) & ~size_t{3};
    }

    // Statistics since the previous call.
    std::string report() {
        std::lock_guard lock(mtx_);
        drain_locked();
        const double rms =
            samples_ ? std::sqrt(square_sum_ / samples_) : 0.0;
        auto db = [](double v) { return v > 0 ? 20 * std::log10(v) : -120.0; };
        char buf[160];
        std::snprintf(buf, sizeof(buf),
                      "frames=%6llu rms=%7.1fdB peak=%7.1fdB "
                      "buffered<=%3.0fms underruns=%llu",
                      static_cast<unsigned long long>(frames_), db(rms),
                      db(peak_), peak_buffered_ / kBytesPerSecond * 1000,
                      static_cast<unsigned long long>(underruns_));
        frames_ = samples_ = underruns_ = 0;
        peak_ = square_sum_ = peak_buffered_ = 0;
        return buf;
    }

    void record() { record_ = true; }

    bool write_wav(const std::filesystem::path& path) {
        std::lock_guard lock(mtx_);
        std::ofstream out(path, std::ios::binary);
        const uint32_t bytes = static_cast<uint32_t>(pcm_.size() * 2);
        auto u32 = [&](uint32_t v) { out.write(reinterpret_cast<char*>(&v), 4); };
        auto u16 = [&](uint16_t v) { out.write(reinterpret_cast<char*>(&v), 2); };
        out.write("RIFF", 4); u32(36 + bytes); out.write("WAVEfmt ", 8);
        u32(16); u16(1); u16(2); u32(44100); u32(176400); u16(4); u16(16);
        out.write("data", 4); u32(bytes);
        out.write(reinterpret_cast<const char*>(pcm_.data()), bytes);
        return static_cast<bool>(out);
    }

private:
    void drain_locked() {
        const auto now = std::chrono::steady_clock::now();
        const double used =
            std::chrono::duration<double>(now - last_).count() * kBytesPerSecond;
        last_ = now;
        if (level_ > 0 && used >= level_) ++underruns_;
        level_ = std::max(0.0, level_ - used);
    }

    std::mutex mtx_;
    std::chrono::steady_clock::time_point last_ =
        std::chrono::steady_clock::now();
    double level_ = 0, peak_buffered_ = 0, peak_ = 0, square_sum_ = 0;
    uint64_t frames_ = 0, samples_ = 0, underruns_ = 0;
    std::atomic<bool> record_{false};
    std::vector<int16_t> pcm_;
};

std::atomic<bool> g_running{true};

void print_status(bridge::ExternalAppSource& source, MeterSink& sink,
                  const char* label) {
    const auto track = source.last_track();
    const auto position = source.current_position_ms();
    std::printf("[%-8s] connected=%d playing=%d pos=%s/%us art=%zuB %s\n",
                label, source.is_connected(), source.is_playing(),
                position ? std::to_string(*position / 1000).c_str() : "?",
                track.duration_ms / 1000, track.artwork_bytes.size(),
                track.artwork_mime.c_str());
    std::printf("           title=\"%s\" artist=\"%s\" album=\"%s\"\n",
                track.title.c_str(), track.artist.c_str(), track.album.c_str());
    std::printf("           %s\n", sink.report().c_str());
    std::fflush(stdout);
}

} // namespace

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8);
    std::string id = "tidal";
    std::string target;
    std::filesystem::path wav;
    int seconds = 15;
    bool controls = false;
    bool serve = false;
    bool fake = false;
    bool keep = false;
    std::filesystem::path mod_dir;
    int port = 8103;
    int dataout_port = 0;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        const bool has_value = i + 1 < argc;
        if (arg == "--source" && has_value) id = argv[++i];
        else if (arg == "--target" && has_value) target = argv[++i];
        else if (arg == "--seconds" && has_value) seconds = std::atoi(argv[++i]);
        else if (arg == "--wav" && has_value) wav = argv[++i];
        else if (arg == "--controls") controls = true;
        else if (arg == "--serve") serve = true;
        else if (arg == "--fake") fake = true;
        else if (arg == "--keep") keep = true;
        else if (arg == "--mod-dir" && has_value) mod_dir = argv[++i];
        else if (arg == "--port" && has_value) port = std::atoi(argv[++i]);
        else if (arg == "--dataout" && has_value) dataout_port = std::atoi(argv[++i]);
        else {
            std::printf("unknown argument %s\n", arg.c_str());
            return 2;
        }
    }
    if (id != "tidal" && id != "ytmusic" && id != "app") return 2;

    wchar_t module[MAX_PATH];
    GetModuleFileNameW(nullptr, module, MAX_PATH);
    const auto dir = std::filesystem::path(module).parent_path();
    if (mod_dir.empty()) mod_dir = dir / "mod";
    std::error_code remove_error;
    std::filesystem::create_directories(mod_dir, remove_error);
    // Every run starts from defaults; an override must not stick to the next.
    if (!keep) {
        std::filesystem::remove(mod_dir / "options.json", remove_error);
        std::filesystem::remove(mod_dir / "rattle.json", remove_error);
        std::filesystem::remove(mod_dir / "session.state", remove_error);
    }
    bridge::log::init(mod_dir / "logs" / "radiox.log",
                      std::string(SR_VERSION) + " (desktop probe)");

    bridge::SessionMarker session;
    const bool crashed = session.begin(mod_dir / "session.state");

    bridge::BridgeStateStore store;
    bridge::PlaybackOptionsStore options(mod_dir / "options.json");
    options.load();
    {
        auto next = options.snapshot();
        next.active_source = id;
        if (!target.empty()) {
            (id == "tidal"     ? next.tidal
             : id == "ytmusic" ? next.ytmusic
                               : next.app).target_exe = target;
        }
        std::string error;
        if (!options.update(next, &error)) {
            std::printf("invalid settings: %s\n", error.c_str());
            return 2;
        }
    }

    MeterSink meter;
    if (!wav.empty()) meter.record();
    const bridge::ExternalAppSource::Sink sink{
        [&](const int16_t* s, size_t f, float g) { return meter.feed(s, f, g); },
        [&] { return meter.buffered(); },
        [] { return true; }};
    auto settings = [](const bridge::ExternalAppOptions& app) {
        return bridge::ExternalAppSource::Settings{
            app.target_exe, app.media_session_id, app.volume_percent};
    };
    bridge::ExternalAppSource tidal("tidal", "Tidal", sink,
                                    settings(options.snapshot().tidal));
    bridge::ExternalAppSource ytmusic("ytmusic", "YouTube Music", sink,
                                      settings(options.snapshot().ytmusic));
    bridge::ExternalAppSource any_app("app", "Any app", sink,
                                      settings(options.snapshot().app), true);
    auto& source = id == "tidal" ? tidal : id == "ytmusic" ? ytmusic : any_app;

    bridge::SourceManager sources;
    sources.set_state_store(&store);
    FakeSource scripted;
    if (fake) {
        sources.register_source(scripted);
    } else {
        sources.register_source(tidal);
    }
    sources.register_source(ytmusic);
    sources.register_source(any_app);
    sources.switch_to(id);
    sources.activate_current_source();

    std::thread publisher([&] {
        while (g_running) {
            sources.publish_source_states();
            std::this_thread::sleep_for(500ms);
        }
    });

    // Stands in for the game's audio callback so the Car Audio test sweep and
    // activity meters work in the dashboard. Its output is discarded.
    bridge::rattle::Controller rattle(mod_dir, false);
    bridge::SafeMode safety;
    safety.on_change([&rattle](bool active) { rattle.set_suppressed(active); });
    if (crashed) safety.enter("crash");
    rattle.load_car_table(dir.parent_path().parent_path() / "data" / "cars.json");
    rattle.set_camera_options(options.snapshot().camera);
    bridge::ForzaDataOut dataout;
    if (dataout_port > 0) {
        const auto udp = static_cast<uint16_t>(dataout_port);
        rattle.telemetry_listening(
            dataout.start(udp, [](float) {},
                          [&rattle](const bridge::DataOutPacket& packet) {
                              rattle.telemetry(packet);
                          }),
            udp);
    }
    bridge::Transport transport;
    transport.chime().configure(options.snapshot().skip.sound,
                                options.snapshot().skip.sound_volume / 100.0f);
    transport.set_backend(bridge::source_transport_backend(sources));
    std::thread mixer([&] {
        std::vector<float> block(1024 * 2);
        auto next = std::chrono::steady_clock::now();
        while (g_running) {
            std::fill(block.begin(), block.end(), 0.0f);
            rattle.process(block.data(), 1024, 2);
            transport.chime().process(block.data(), 1024, 2, GetTickCount64());
            next += std::chrono::microseconds(21333);
            std::this_thread::sleep_until(next);
        }
    });

    std::thread server;
    if (serve) {
        // Stand in for the game so the dashboard shows its normal controls.
        store.set_game(true, "desktop-probe", 1, true);
        store.set_ui_integrity(true);
        server = std::thread([&] {
            bridge::ServerConfig cfg;
            cfg.port = static_cast<uint16_t>(port);
            const auto bridge_dir = dir.parent_path().parent_path();
            cfg.ui_dist_dir = bridge_dir / "ui" / "dist";
            cfg.locales_dir = bridge_dir / "locales";
            cfg.mod_dir = mod_dir;
            cfg.game = "desktop_probe.exe";
            cfg.safety = &safety;
            bridge::run_server(
                cfg, store, options, sources,
                [&](const bridge::PlaybackOptions& next) {
                    tidal.configure(settings(next.tidal));
                    ytmusic.configure(settings(next.ytmusic));
                    any_app.configure(settings(next.app));
                },
                [](const std::string&) { return false; }, g_running, &rattle,
                &transport);
        });
        std::printf("Dashboard: http://127.0.0.1:%d\n", port);
    }

    auto wait = [&](int count, const char* label) {
        for (int i = 0; i < count; ++i) {
            std::this_thread::sleep_for(1s);
            print_status(source, meter, label);
        }
    };
    wait(seconds, "observe");
    if (controls) {
        source.pause_at_audio_boundary();
        std::printf("--> pause\n");
        wait(4, "paused");
        source.resume_rewound(1000);
        std::printf("--> play\n");
        wait(5, "resumed");
        std::printf("--> next: %d\n", source.next_track());
        wait(8, "next");
        std::printf("--> previous: %d\n", source.previous_track());
        wait(8, "previous");
        std::printf("--> restart: %d\n", source.restart_current_track());
        wait(2, "restart");
        // Right after a restart, "previous" should reach the earlier song.
        std::printf("--> previous: %d\n", source.previous_track());
        wait(5, "previous");
        source.pause_at_audio_boundary();  // leave the app quiet
        std::printf("--> pause\n");
        wait(3, "end");
    }

    if (!wav.empty()) {
        std::printf("wav %s\n", meter.write_wav(wav) ? "written" : "failed");
    }
    g_running = false;
    dataout.stop();
    if (server.joinable()) server.join();
    publisher.join();
    mixer.join();
    tidal.shutdown();
    ytmusic.shutdown();
    any_app.shutdown();
    bridge::log::shutdown();
    session.end_clean();
    return 0;
}
