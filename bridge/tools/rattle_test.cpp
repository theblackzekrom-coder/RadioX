// Offline checks for the Bass Rattle engine and controller (no game required).
//
//   rattle_test <bridge\data\cars.json> [output-folder]
//
// Writes demo WAVs of the test sweep (interior and exterior) when a folder is
// given. Exit code 0 = all checks passed.

#include "../src/log_file.h"
#include "../src/options.h"
#include "../src/rattle_controller.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <new>
#include <string>
#include <vector>

namespace {
std::atomic<bool> g_counting{false};
std::atomic<int> g_allocations{0};
}  // namespace

void* operator new(std::size_t size) {
    if (g_counting) ++g_allocations;
    if (void* p = std::malloc(size ? size : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

using namespace bridge::rattle;

namespace {

constexpr size_t kBlock = 1024;
int g_failures = 0;

void check(bool ok, const std::string& what) {
    std::printf("%s  %s\n", ok ? "pass" : "FAIL", what.c_str());
    if (!ok) ++g_failures;
}

struct Result {
    float peak_activity[kEmitterCount] = {};
    float end_activity[kEmitterCount] = {};
    float frequency[kEmitterCount] = {};
    double added_rms[2] = {};  // output minus input
    float max_abs = 0;
    bool finite = true;
};

// Feeds a stereo sine and reports what the engine did to it.
Result run_tone(Engine& engine, float hz, float amp_left, float amp_right,
                float seconds) {
    Result r;
    std::vector<float> block(kBlock * 2), dry(kBlock * 2);
    const size_t blocks = static_cast<size_t>(seconds * kSampleRate / kBlock);
    size_t n = 0;
    double sum[2] = {};
    for (size_t b = 0; b < blocks; ++b) {
        for (size_t i = 0; i < kBlock; ++i, ++n) {
            const float s = static_cast<float>(
                std::sin(6.283185307179586 * hz * n / kSampleRate));
            block[i * 2] = dry[i * 2] = s * amp_left;
            block[i * 2 + 1] = dry[i * 2 + 1] = s * amp_right;
        }
        engine.process(block.data(), kBlock, 2);
        for (size_t i = 0; i < kBlock * 2; ++i) {
            if (!std::isfinite(block[i])) r.finite = false;
            r.max_abs = std::max(r.max_abs, std::fabs(block[i]));
            const double d = block[i] - dry[i];
            sum[i & 1] += d * d;
        }
        for (int e = 0; e < kEmitterCount; ++e) {
            r.peak_activity[e] = std::max(r.peak_activity[e], engine.activity(e));
            r.end_activity[e] = engine.activity(e);
            r.frequency[e] = engine.frequency(e);
        }
    }
    for (int c = 0; c < 2; ++c) r.added_rms[c] = std::sqrt(sum[c] / (blocks * kBlock));
    return r;
}

enum { Trunk, Plate, Glass, DoorL, DoorR, Dash, MirrorL, MirrorR };

void write_wav(const std::filesystem::path& path, const std::vector<float>& pcm) {
    std::ofstream out(path, std::ios::binary);
    const uint32_t bytes = static_cast<uint32_t>(pcm.size() * 2);
    auto u32 = [&](uint32_t v) { out.write(reinterpret_cast<char*>(&v), 4); };
    auto u16 = [&](uint16_t v) { out.write(reinterpret_cast<char*>(&v), 2); };
    out.write("RIFF", 4); u32(36 + bytes); out.write("WAVEfmt ", 8);
    u32(16); u16(1); u16(2); u32(48000); u32(192000); u16(4); u16(16);
    out.write("data", 4); u32(bytes);
    for (float s : pcm) {
        u16(static_cast<uint16_t>(static_cast<int16_t>(
            std::clamp(s, -1.0f, 1.0f) * 32767.0f)));
    }
}

void engine_checks() {
    {
        Engine e;
        const Result r = run_tone(e, 60, 0.6f, 0.6f, 1);
        check(r.added_rms[0] == 0 && r.peak_activity[Plate] == 0,
              "disabled: output untouched, no activity");
    }
    {
        Engine e;
        e.set_enabled(true);
        const Result r = run_tone(e, 62, 0.5f, 0.5f, 3);
        check(r.peak_activity[Plate] > 0.5f, "62 Hz drives the license plate");
        check(r.end_activity[Plate] > 0.5f, "sustained note keeps buzzing");
        check(std::fabs(r.frequency[Plate] - 62) < 2, "modulation tracks 62 Hz");
        check(r.added_rms[0] > 0.005, "rattle audio is added");
        check(r.finite && r.max_abs <= 1.0f, "output finite and within full scale");
        const Result tail = run_tone(e, 62, 0, 0, 3);
        check(tail.end_activity[Plate] == 0 && tail.end_activity[Trunk] == 0,
              "rattle decays to silence after the note");
    }
    {
        Engine e;
        e.set_enabled(true);
        const Result r = run_tone(e, 38, 0.5f, 0.5f, 2);
        check(r.peak_activity[Trunk] > 0.5f &&
                  r.peak_activity[Trunk] > r.peak_activity[MirrorL],
              "38 Hz favours the trunk over the mirror");
    }
    {
        Engine e;
        e.set_enabled(true);
        const Result r = run_tone(e, 1000, 0.8f, 0.8f, 1);
        float most = 0;
        for (float a : r.peak_activity) most = std::max(most, a);
        check(most == 0, "1 kHz alone rattles nothing");
    }
    {
        Engine e;
        e.set_enabled(true);
        const Result r = run_tone(e, 72, 0.01f, 0.01f, 1);
        check(r.peak_activity[DoorL] == 0, "quiet bass stays under the threshold");
    }
    {
        Engine e;
        e.set_enabled(true);
        const Result r = run_tone(e, 72, 0.6f, 0.0f, 2);
        check(r.peak_activity[DoorL] > 0.3f && r.peak_activity[DoorR] == 0,
              "left-only bass moves only the left door");
        check(r.added_rms[0] > r.added_rms[1] * 1.5, "and sounds mostly on the left");
    }
    {
        Engine loose, dead;
        loose.set_enabled(true);
        dead.set_enabled(true);
        dead.set_deadening(1.0f);
        const Result a = run_tone(loose, 62, 0.3f, 0.3f, 2);
        const Result b = run_tone(dead, 62, 0.3f, 0.3f, 2);
        check(b.added_rms[0] < a.added_rms[0] * 0.2, "deadening cuts the rattle");
        Engine tight;
        tight.set_enabled(true);
        tight.set_looseness(0.5f);
        const Result c = run_tone(tight, 62, 0.3f, 0.3f, 2);
        check(c.added_rms[0] < a.added_rms[0] * 0.7, "a tight car rattles less");
    }
    {
        Engine e;
        e.set_enabled(true);
        e.set_exterior(true);
        const Result r = run_tone(e, 72, 0.6f, 0.6f, 2);
        check(r.peak_activity[DoorL] == 0 && r.peak_activity[Dash] == 0,
              "exterior camera mutes the panels");
        check(r.peak_activity[Plate] > 0, "exterior camera keeps the plate");
    }
    {
        Engine e;
        e.set_enabled(true);
        e.params(Plate).muted = true;
        const Result r = run_tone(e, 62, 0.5f, 0.5f, 1);
        check(r.peak_activity[Plate] == 0, "muted emitter reports no activity");
    }
    for (int channels : {1, 6}) {
        Engine e;
        e.set_enabled(true);
        std::vector<float> block(kBlock * channels + 1, 0.4f);
        block.back() = 123.0f;
        for (int i = 0; i < 50; ++i) e.process(block.data(), kBlock, channels);
        check(block.back() == 123.0f, std::to_string(channels) +
                                          " channels: no write past the buffer");
    }
}

void sweep_checks(const std::filesystem::path& out_dir) {
    for (const bool exterior : {false, true}) {
        Engine e;
        e.set_exterior(exterior);
        e.start_test_sweep();
        check(e.test_active(), "sweep is pending as soon as it is requested");
        std::vector<float> all, block(kBlock * 2);
        float peak[kEmitterCount] = {};
        for (int b = 0; b < 480; ++b) {  // about 10 s
            std::fill(block.begin(), block.end(), 0.0f);
            e.process(block.data(), kBlock, 2);
            all.insert(all.end(), block.begin(), block.end());
            for (int i = 0; i < kEmitterCount; ++i) {
                peak[i] = std::max(peak[i], e.activity(i));
            }
        }
        std::printf("      %s sweep peaks:", exterior ? "exterior" : "interior");
        for (int i = 0; i < kEmitterCount; ++i) {
            std::printf(" %s=%.2f", kEmitters[i].id, peak[i]);
        }
        std::printf("\n");
        bool all_fire = true;
        for (int i = 0; i < kEmitterCount; ++i) {
            if (!exterior || kEmitters[i].exterior_gain > 0) all_fire &= peak[i] > 0.1f;
        }
        check(all_fire, "sweep exercises every audible emitter, even when disabled");
        check(!e.test_active(), "sweep ends");
        check(std::all_of(block.begin(), block.end(), [](float v) { return v == 0; }),
              "silent again after the sweep tail");
        if (!out_dir.empty()) {
            write_wav(out_dir / (exterior ? "rattle-sweep-exterior.wav"
                                          : "rattle-sweep-interior.wav"), all);
        }
    }
}

void realtime_checks() {
    const auto dir = std::filesystem::temp_directory_path() / "rattle_test_mod";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir / "rattles");
    write_wav(dir / "rattles" / "trunk.wav", std::vector<float>(9600, 0.25f));
    {
        Controller c(dir, true);
        std::string error;
        check(c.apply_json("{\"enabled\":true,\"deadening\":0}", error), "settings apply");
        check(c.status_json().find("\"sample\":true") != std::string::npos,
              "sample layer loads from rattles/");
        std::vector<float> block(kBlock * 2);
        c.start_test();
        g_allocations = 0;
        g_counting = true;
        const auto start = std::chrono::steady_clock::now();
        for (int b = 0; b < 2000; ++b) {
            for (size_t i = 0; i < kBlock; ++i) {
                const float s = 0.6f * static_cast<float>(
                    std::sin(6.283185307179586 * 55 * (b * kBlock + i) / kSampleRate));
                block[i * 2] = block[i * 2 + 1] = s;
            }
            if (b % 50 == 0) {  // camera and mix changes between blocks
                g_counting = false;
                c.camera_press();
                g_counting = true;
            }
            c.process(block.data(), kBlock, 2);
            if (b % 100 == 0) c.idle();
        }
        const double used = std::chrono::duration<double>(
            std::chrono::steady_clock::now() - start).count();
        g_counting = false;
        check(g_allocations == 0, "no allocations in the audio path");
        const double share = used / (2000 * kBlock / kSampleRate) * 100;
        std::printf("      cost: %.2f%% of one core, all emitters busy\n", share);
        check(share < 10, "cost is small");

        check(!c.apply_json("{\"carLooseness\":50}", error), "no car: profile refused");
        c.set_car(2501, 1, 8);  // no table loaded: the fallback
        check(c.status_json().find("\"looseness\":135") != std::string::npos,
              "class C V8 defaults to a loose profile");
        c.set_car(1234, 5, 6);
        check(c.status_json().find("\"looseness\":50") != std::string::npos,
              "class S2 defaults to a tight profile");
        c.set_car(0, 0, 0);
        check(c.status_json().find("\"ordinal\":1234") != std::string::npos,
              "menu packets keep the last car");
        check(c.apply_json("{\"carLooseness\":170}", error), "car profile saves");
        check(c.apply_json("{\"emitter\":{\"id\":\"plate\",\"level\":40,\"muted\":true},"
                           "\"camera\":\"exterior\"}", error), "emitter update applies");
        check(!c.apply_json("{\"emitter\":{\"id\":\"nope\"}}", error), "unknown emitter refused");
        check(!c.apply_json("{\"camera\":\"drone\"}", error), "unknown camera refused");
        check(!c.apply_json("{broken", error), "bad JSON refused");
        check(!c.apply_json(std::string(200, '['), error), "deep nesting refused");
    }
    {
        Controller c(dir, false);
        c.set_car(1234, 5, 6);
        const std::string s = c.status_json();
        check(s.find("\"enabled\":true") != std::string::npos &&
                  s.find("\"cameraMode\":\"exterior\"") != std::string::npos &&
                  s.find("\"looseness\":170,\"custom\":true") != std::string::npos &&
                  s.find("\"level\":40,\"muted\":true") != std::string::npos,
              "settings and car profile survive a restart");
        std::string error;
        c.apply_json("{\"carLooseness\":null}", error);
        check(c.status_json().find("\"looseness\":50,\"custom\":false") != std::string::npos,
              "profile returns to automatic");
    }
    std::filesystem::remove_all(dir);
}

bool has(const Controller& c, const std::string& text) {
    return c.status_json().find(text) != std::string::npos;
}

void car_table_checks(const std::filesystem::path& table_path) {
    CarTable table;
    check(table.load(table_path) && table.size() == 933, "car table loads all 933 cars");
    const CarInfo* toyota = table.find(247);
    check(toyota && toyota->display_name() == "1969 Toyota 2000GT" &&
              toyota->type == "Rare Classics", "ordinal 247 is the 1969 Toyota 2000GT");
    check(!table.find(999999) && !table.find(0), "unknown ordinal is not found");

    check(car_looseness("Classic Muscle", 1969) > 1.5f &&
              car_looseness("Modern Muscle", 2018) < car_looseness("Retro Muscle", 1995) &&
              car_looseness("Modern Supercars", 2019) < 0.6f &&
              car_looseness("Hypercars", 2020) < car_looseness("Pickups & 4x4's", 2020) &&
              car_looseness("Cult Cars", 1963) > car_looseness("Cult Cars", 2014) &&
              car_looseness("", 1950) > car_looseness("", 2022),
          "old and muscle cars are looser than modern supercars");

    // A car of each kind, picked from the table itself.
    int muscle = 0, super = 0;
    for (int id = 1; id < 20000; ++id) {
        const CarInfo* car = table.find(id);
        if (!car) continue;
        if (!muscle && car->type == "Classic Muscle") muscle = id;
        if (!super && car->type == "Modern Supercars" && car->year >= 2010) super = id;
    }

    const auto dir = std::filesystem::temp_directory_path() / "rattle_test_cars";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    {
        Controller c(dir, false);
        c.load_car_table(table_path);
        // Class and cylinders that the fallback would judge the other way round.
        c.set_car(muscle, 5, 4);
        const int expected = static_cast<int>(std::lround(
            car_looseness("Classic Muscle", table.find(muscle)->year) * 100));
        check(has(c, "\"looseness\":" + std::to_string(expected) +
                         ",\"custom\":false,\"basis\":\"table\""),
              "table beats class and cylinders");
        check(has(c, "\"name\":\"" + std::to_string(table.find(muscle)->year)),
              "status carries the car name");
        c.set_car(super, 0, 8);
        check(has(c, "\"basis\":\"table\"") && has(c, "\"type\":\"Modern Supercars\""),
              "modern supercar comes from the table");
        c.set_car(999999, 1, 8);
        check(has(c, "\"name\":\"\"") &&
                  has(c, "\"looseness\":135,\"custom\":false,\"basis\":\"fallback\""),
              "unknown ordinal falls back to class and cylinders");
        std::string error;
        c.set_car(muscle, 5, 4);
        c.apply_json("{\"carLooseness\":20}", error);
        check(has(c, "\"looseness\":20,\"custom\":true,\"basis\":\"saved\""),
              "saved looseness overrides the table");
    }
    {
        Controller c(dir, false);
        c.load_car_table(dir / "missing.json");
        c.set_car(247, 1, 8);
        check(has(c, "\"basis\":\"fallback\""), "missing table uses the fallback");
    }
    std::filesystem::remove_all(dir);
}

bridge::DataOutPacket packet(bool race_on, int ordinal) {
    return {race_on, ordinal, 3, 8};
}

void dataout_checks() {
    char raw[324] = {};
    auto put = [&](int offset, int32_t value) { std::memcpy(raw + offset, &value, 4); };
    put(0, 1);
    put(212, 247);
    put(216, 4);
    put(228, 6);
    bridge::DataOutPacket p;
    check(bridge::parse_dataout_packet(raw, 324, p) && p.race_on && p.ordinal == 247 &&
              p.car_class == 4 && p.cylinders == 6, "packet fields parse");
    check(!bridge::parse_dataout_packet(raw, 231, p), "short packet is rejected");

    bridge::DataOutStats stats;
    check(stats.stale(10000) && stats.per_second(10000) == 0, "no packets: stale");
    for (int i = 0; i < 120; ++i) stats.on_packet(10000 + i * 1000 / 60, packet(true, 247));
    const uint64_t end = 10000 + 119 * 1000 / 60;
    check(stats.per_second(end) >= 52 && stats.per_second(end) <= 62,
          "60 Hz reads as about 60 packets per second");
    check(!stats.stale(end + 2999) && stats.stale(end + 3000), "stale after 3 seconds");
    check(stats.per_second(end + 1500) == 0, "rate drops to zero when packets stop");
    stats.on_packet(end + 5000, packet(false, 0));
    check(stats.last_ordinal() == 247 && !stats.driving(end + 5000),
          "menu packets keep the last car ID and are not driving");
}

void camera_checks() {
    CameraCycle cycle;
    check(std::string(cycle.current().id) == "chase_far" && !cycle.current().interior,
          "starts on the default chase camera");
    std::string seen;
    for (int i = 0; i < 6; ++i) {
        cycle.next();
        seen += std::string(cycle.current().id) + (cycle.current().interior ? "(in) " : " ");
    }
    check(seen == "driver(in) cockpit(in) hood bumper chase_near chase_far ",
          "cycles the default order and wraps");
    cycle.configure("hood,driver,bumper", "bumper");
    check(std::string(cycle.current().id) == "bumper", "custom order and default");
    cycle.next();
    cycle.configure("hood,driver,bumper", "bumper");
    check(std::string(cycle.current().id) == "hood", "same settings keep the position");
    cycle.reset();
    check(std::string(cycle.current().id) == "bumper", "reset returns to the default");
    cycle.configure("hood,hood", "nothing");
    check(std::string(cycle.current().id) == "chase_far", "invalid order falls back");

    check(camera_key_code("tab") == 9 && camera_key_code("F9") == 0x78 &&
              camera_key_code("c") == 'C' && camera_key_code("None") == 0 &&
              camera_key_code("F25") < 0 && camera_key_code("banana") < 0,
          "key names");
    check(camera_button_mask("RB") == 0x0200 && camera_button_mask("view") == 0x0020 &&
              camera_button_mask("None") == 0 && camera_button_mask("R9") < 0,
          "controller button names");

    PressDetector d;
    InputSample up;
    up.focused = true;
    InputSample key = up, pad = up, resync = up, alt_tab = up, away;
    key.camera_key = true;
    pad.camera_button = true;
    resync.resync_key = true;
    alt_tab.camera_key = alt_tab.modifier = true;
    check(!d.step(key).camera, "a key held at the first poll is not a press");
    d.step(up);
    check(d.step(key).camera, "key press counts");
    check(!d.step(key).camera, "holding it counts once");
    d.step(up);
    check(d.step(pad).camera, "controller button counts");
    d.step(up);
    check(d.step(resync).resync, "resync key is reported");
    d.step(up);
    check(!d.step(alt_tab).camera, "Alt+Tab is ignored");
    away.camera_key = away.camera_button = true;
    check(!d.step(away).camera, "nothing counts without focus");
    check(!d.step(key).camera, "key still held when focus returns is ignored");

    const auto dir = std::filesystem::temp_directory_path() / "rattle_test_camera";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    {
        Controller c(dir, false);
        c.telemetry_port(5301);
        check(has(c, "\"listening\":false,\"failed\":false,\"port\":5301"),
              "port not tried yet is not a failure");
        c.telemetry_listening(false, 5301);
        check(has(c, "\"failed\":true"), "busy port is reported");
        check(has(c, "\"cameraMode\":\"auto\",\"camera\":\"exterior\""),
              "automatic by default, on the chase camera");
        c.camera_press();  // no Data Out yet: counted
        check(has(c, "\"camera\":\"interior\"") && has(c, "\"view\":\"driver\"") &&
                  has(c, "\"gate\":\"unchecked\""),
              "press follows the game into the driver view");
        std::string error;
        c.apply_json("{\"camera\":\"exterior\"}", error);
        check(has(c, "\"camera\":\"exterior\"") && has(c, "\"view\":\"driver\""),
              "manual override wins but tracking continues");
        c.apply_json("{\"camera\":\"auto\"}", error);
        check(has(c, "\"camera\":\"interior\""), "back to automatic");
        c.camera_resync();
        check(has(c, "\"view\":\"chase_far\""), "resync returns to the chase camera");
        c.camera_press();
        c.telemetry({true, 247, 3, 6});
        check(has(c, "\"view\":\"chase_far\"") && has(c, "\"gate\":\"open\""),
              "first packet discards presses made before it");
        c.camera_press();
        check(has(c, "\"view\":\"driver\""), "press counts while driving");
        c.telemetry({false, 0, 0, 0});
        c.camera_press();
        check(has(c, "\"view\":\"driver\"") && has(c, "\"gate\":\"notDriving\""),
              "menu presses are ignored");
        check(has(c, "\"lastCarId\":247") && has(c, "\"stale\":false"),
              "diagnostic reports the car and fresh packets");
    }
    std::filesystem::remove_all(dir);

    bridge::PlaybackOptions options;
    options.camera = {"C", "Y", "F10", "driver,hood", "hood"};
    bridge::PlaybackOptions parsed;
    check(bridge::parse_options_json(bridge::options_to_json(options), parsed) &&
              parsed.camera.key == "C" && parsed.camera.button == "Y" &&
              parsed.camera.resync_key == "F10" &&
              parsed.camera.order == "driver,hood" && parsed.camera.default_view == "hood",
          "camera settings round-trip through options.json");
    std::string json = bridge::options_to_json(bridge::PlaybackOptions{});
    json.replace(json.find("\"cameraKey\":\"Tab\""), 17, "\"cameraKey\":\"Bad\"");
    bridge::PlaybackOptions bad;
    check(bridge::parse_options_json(json, bad) && bad.camera.key == "Tab" &&
              bad.camera.button == "RB", "bad key name keeps the FH5 default");
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: rattle_test <cars.json> [output-folder]\n");
        return 2;
    }
    const std::filesystem::path table = argv[1];
    const std::filesystem::path out_dir = argc > 2 ? argv[2] : "";
    if (!out_dir.empty()) std::filesystem::create_directories(out_dir);
    engine_checks();
    sweep_checks(out_dir);
    realtime_checks();
    car_table_checks(table);
    dataout_checks();
    camera_checks();
    std::printf("%s (%d failed)\n", g_failures ? "FAILED" : "ALL PASSED", g_failures);
    return g_failures ? 1 : 0;
}
