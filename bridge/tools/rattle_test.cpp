// Offline checks for the Bass Rattle engine and controller (no game required).
//
//   rattle_test <bridge\data\cars.json> [output-folder]
//
// Writes demo WAVs of the test sweep (interior and exterior) when a folder is
// given. Exit code 0 = all checks passed.

#include "../src/log_file.h"
#include "../src/options.h"
#include "../src/rattle_controller.h"
#include "../src/transport.h"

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
thread_local bool g_counting = false;  // per thread: only the audio thread is counted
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
        // Music at radio volume: far below the fixed thresholds on its own.
        Engine e;
        e.set_enabled(true);
        const Result r = run_tone(e, 62, 0.07f, 0.07f, 3);
        check(r.peak_activity[Plate] > 0.5f, "modest bass is raised enough to rattle");
        const Result tail = run_tone(e, 62, 0, 0, 3);
        check(tail.end_activity[Plate] == 0, "and silence is not amplified");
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

// Simulated controller and keyboard for the skip bindings.
constexpr uint16_t kUp = 0x0001, kDown = 0x0002, kLeft = 0x0004, kRight = 0x0008;
constexpr uint16_t kLS = 0x0040, kRS = 0x0080, kRB = 0x0200;

SkipOptions chord_mode() {
    SkipOptions s;
    s.pad_mode = "chord";
    return s;
}

struct Pad {
    PressDetector detector;
    SkipOptions skip = chord_mode();
    // One poll with the given buttons on controller `slot`.
    InputEvents poll(uint16_t buttons, int slot = 0) {
        InputSample s;
        s.focused = true;
        s.pads[slot] = buttons;
        return detector.step(s, skip);
    }
};

void chord_checks() {
    {
        Pad p;
        p.poll(0);
        auto e = p.poll(kDown);
        auto f = p.poll(0);
        auto g = p.poll(kLeft);
        p.poll(0);
        auto h = p.poll(kRS);
        check(!e.next && !f.next && !g.previous && !h.next && !h.previous,
              "chord mode: no single button skips");
        check(p.poll(kRS | kDown).next, "hold RS, tap D-pad Down: next");
        auto held = p.poll(kRS | kDown);
        check(!held.next && !held.previous, "a held chord fires once");
        p.poll(kRS);
        check(p.poll(kRS | kLeft).previous, "hold RS, tap D-pad Left: previous");
        p.poll(kRS);
        auto right = p.poll(kRS | kRight);
        p.poll(kRS);
        auto up = p.poll(kRS | kUp);
        check(!right.next && !right.previous && !up.next && !up.previous,
              "other D-pad directions do nothing by default");
        p.poll(kRS);
        auto both = p.poll(kRS | kDown | kLeft);
        check(!both.next && !both.previous, "both directions at once are ignored");
    }
    {
        Pad p;
        p.poll(0);
        auto together = p.poll(kRS | kDown);
        check(!together.next, "pressing both in the same instant does not count");
        p.poll(0);
        p.poll(kDown);
        auto late = p.poll(kDown | kRS);
        check(!late.next, "the modifier must be held before the tap");
        p.poll(0);
        p.poll(kRS, 0);
        InputSample s;
        s.focused = true;
        s.pads[0] = kRS;
        s.pads[1] = kDown;
        check(!p.detector.step(s, p.skip).next, "two controllers cannot form one chord");
    }
    {
        Pad p;
        p.skip.pad_modifier = "RB";
        p.skip.pad_next = "DPadRight";
        p.poll(0, 2);
        p.poll(kRB, 2);
        check(p.poll(kRB | kRight, 2).next, "rebound chord works on any controller");
        p.skip.pad_modifier = "None";
        p.poll(kRB, 2);
        check(!p.poll(kRB | kRight, 2).next, "modifier None turns the chord off");
    }
    {
        Pad p;
        p.poll(kRS);
        InputSample away;
        away.pads[0] = kRS | kDown;
        check(!p.detector.step(away, p.skip).next, "no skip without focus");
        check(!p.poll(kRS | kDown).next, "a chord held when focus returns is ignored");
    }

    // Keyboard: simulated key state through the same sampling the mod uses.
    const CameraOptions camera;
    SkipOptions skip;
    PressDetector d;
    auto poll = [&](std::initializer_list<int> keys) {
        InputSample s;
        s.focused = true;
        sample_keyboard(s, camera, skip, [&](int code) {
            return std::find(keys.begin(), keys.end(), code) != keys.end();
        });
        return d.step(s, skip);
    };
    constexpr int ctrl = 0x11, shift = 0x10, alt = 0x12, win = 0x5B;
    constexpr int media_next = 0xB0, media_prev = 0xB1;
    poll({});
    check(!poll({'N'}).next, "N alone does nothing");
    poll({});
    poll({ctrl});
    check(poll({ctrl, 'N'}).next, "Ctrl+N: next");
    check(!poll({ctrl, 'N'}).next, "holding Ctrl+N fires once");
    poll({ctrl});
    check(poll({ctrl, 'B'}).previous, "Ctrl+B: previous");
    poll({});
    check(poll({ctrl, shift, 'N'}).next, "works with Shift (clutch) held");
    poll({});
    const bool with_alt = poll({ctrl, alt, 'N'}).next;
    poll({});
    const bool with_win = poll({ctrl, win, 'N'}).next;
    check(!with_alt && !with_win, "extra Alt or Windows key is not a match");
    poll({'N'});
    check(!poll({'N', ctrl}).next, "key held before Ctrl is not a press");
    poll({});
    check(poll({media_next}).media_next, "media next key");
    poll({});
    check(poll({media_prev}).media_previous, "media previous key");
    skip.media_keys = false;
    poll({});
    check(!poll({media_next}).media_next, "media keys can be turned off");
    skip.key_next = "F7";
    poll({});
    check(poll({0x76}).next, "single-key hotkey when configured");
    skip.key_next = "None";
    poll({});
    check(!poll({ctrl, 'N'}).next, "None disables a hotkey");

    Hotkey hotkey;
    check(parse_hotkey("ctrl+shift+F5", hotkey) && hotkey.ctrl && hotkey.shift &&
              !hotkey.alt && hotkey.key == 0x74, "hotkey with two modifiers");
    check(!parse_hotkey("Ctrl+", hotkey) && !parse_hotkey("Ctrl+None", hotkey) &&
              !parse_hotkey("Ctrl+Ctrl+N", hotkey) && !parse_hotkey("Meta+N", hotkey),
          "bad hotkeys are rejected");
    auto valid = [&](auto change) {
        SkipOptions s = chord_mode();
        change(s);
        return validate_skip_options(s, camera);
    };
    check(valid([](SkipOptions&) {}), "default bindings are valid");
    check(!valid([](SkipOptions& s) { s.pad_next = "RS"; }) &&
              !valid([](SkipOptions& s) { s.pad_next = "DPadLeft"; }) &&
              !valid([](SkipOptions& s) { s.pad_modifier = "RB"; }) &&
              !valid([](SkipOptions& s) { s.key_next = "Ctrl+B"; }) &&
              !valid([](SkipOptions& s) { s.key_next = "Tab"; }),
          "clashing bindings are rejected");

    bridge::PlaybackOptions options;
    options.skip = chord_mode();
    options.skip.pad_modifier = "LB";
    options.skip.pad_next = "DPadRight";
    options.skip.pad_previous = "DPadUp";
    options.skip.key_next = "F7";
    options.skip.key_previous = "None";
    options.skip.media_keys = options.skip.sound = false;
    options.skip.sound_volume = 75;
    bridge::PlaybackOptions parsed;
    check(bridge::parse_options_json(bridge::options_to_json(options), parsed) &&
              parsed.skip.pad_mode == "chord" && parsed.skip.pad_modifier == "LB" &&
              parsed.skip.pad_next == "DPadRight" &&
              parsed.skip.pad_previous == "DPadUp" && parsed.skip.key_next == "F7" &&
              parsed.skip.key_previous == "None" && !parsed.skip.media_keys &&
              !parsed.skip.sound && parsed.skip.sound_volume == 75,
          "skip settings round-trip through options.json");
    options.skip.pad_next = "LB";
    bridge::PlaybackOptions clash;
    check(bridge::parse_options_json(bridge::options_to_json(options), clash) &&
              clash.skip.pad_mode == "single" && clash.skip.pad_modifier == "RS" &&
              clash.skip.pad_next == "DPadDown" &&
              clash.skip.sound_volume == 75,
          "clashing bindings in the file fall back to defaults");
}

// A player whose calls are recorded.
struct Player {
    uint64_t now = 100000;
    bool playing = true, external = false;
    bool can_previous = true, can_next = true;
    std::optional<uint32_t> position = 0;
    std::string source = "tidal", calls;
    bridge::TransportBackend backend() {
        bridge::TransportBackend b;
        b.source_id = [this] { return source; };
        b.is_playing = [this] { return playing; };
        b.position_ms = [this] { return position; };
        b.restart = [this] { calls += "restart "; return true; };
        // Like the real players, skipping starts playback.
        b.next = [this] { calls += "next "; playing |= can_next; return can_next; };
        b.previous = [this] {
            calls += "previous ";
            playing |= can_previous;
            return can_previous;
        };
        b.pause = [this] { calls += "pause "; playing = false; };
        b.resume = [this] { calls += "resume "; playing = true; };
        b.receives_media_keys = [this] { return external; };
        return b;
    }
};

void transport_checks() {
    using bridge::TransportAction;
    for (const char* source : {"tidal", "spotify"}) {
        Player p;
        p.source = source;
        bridge::Transport t([&p] { return p.now; });
        t.set_backend(p.backend());
        auto run = [&](TransportAction a) {
            p.calls.clear();
            p.now += 5000;
            return std::string(t.request(a).performed);
        };
        const std::string name = source;
        p.position = 45000;
        check(run(TransportAction::Previous) == "restart" && p.calls == "restart ",
              name + ": previous after 3 s restarts the track");
        p.position = 3001;
        check(run(TransportAction::Previous) == "restart", name + ": 3.001 s restarts");
        p.position = 3000;
        check(run(TransportAction::Previous) == "previous", name + ": 3.000 s goes back");
        p.position = 800;
        check(run(TransportAction::Previous) == "previous" && p.calls == "previous ",
              name + ": previous near the start goes back");
        p.position = std::nullopt;
        check(run(TransportAction::Previous) == "previous",
              name + ": unknown position goes back");
        p.position = 800;
        p.can_previous = false;
        check(run(TransportAction::Previous) == "restart" &&
                  p.calls == "previous restart ",
              name + ": with no earlier track, restart");
    }
    Player p;
    bridge::Transport t([&p] { return p.now; });
    t.set_backend(p.backend());
    auto at = [&](uint64_t ms, TransportAction a) {
        p.now = ms;
        return std::string(t.request(a).performed);
    };
    // Debounce.
    check(at(1000, TransportAction::Next) == "next", "first next runs");
    check(at(1399, TransportAction::Next) == "ignored", "repeat within 400 ms ignored");
    check(at(1400, TransportAction::Next) == "next",
          "400 ms later runs; ignored repeats do not extend the wait");
    check(at(1500, TransportAction::Previous) == "previous",
          "the other direction has its own debounce");
    check(at(1600, TransportAction::PlayPause) == "pause" &&
              at(1700, TransportAction::PlayPause) == "ignored",
          "play/pause is debounced too");

    // A stale position right after our own change must not trap previous.
    p.playing = true;
    p.position = 60000;
    check(at(10000, TransportAction::Previous) == "restart", "restart first");
    check(at(11000, TransportAction::Previous) == "previous",
          "second press goes back although the position still reads 60 s");
    check(at(20000, TransportAction::Previous) == "restart", "later it restarts again");
    check(at(30000, TransportAction::Next) == "next", "next");
    check(at(30500, TransportAction::Previous) == "previous",
          "previous right after next goes back");

    // Skipping while paused (for instance in a menu) stays paused.
    p.playing = false;
    p.calls.clear();
    at(40000, TransportAction::Next);
    check(p.calls == "next pause " && !p.playing, "next while paused stays paused");
    p.position = 60000;
    p.calls.clear();
    at(50000, TransportAction::Previous);
    check(p.calls == "restart pause " && !p.playing, "restart while paused stays paused");
    check(at(60000, TransportAction::PlayPause) == "play" && p.playing, "toggle resumes");

    // Media keys that Windows already delivers to the player.
    p.external = true;
    p.calls.clear();
    p.now = 70000;
    check(std::string(t.request(TransportAction::Next, true).performed) == "system" &&
              p.calls.empty(), "media key the player already receives is not doubled");
    p.now = 80000;
    check(std::string(t.request(TransportAction::Next, false).performed) == "next",
          "the chord still skips that player");
    p.external = false;
    p.now = 90000;
    check(std::string(t.request(TransportAction::Next, true).performed) == "next",
          "media key skips a player Windows does not reach");

    const uint32_t sounds = t.chime().requested();
    p.can_next = false;
    check(at(100000, TransportAction::Next) == "failed" &&
              t.chime().requested() == sounds, "no sound when the skip fails");
    t.chime().configure(false, 0.5f);
    p.can_next = true;
    at(110000, TransportAction::Next);
    check(t.chime().requested() == sounds, "no sound when switched off");

    // Queued commands run on the worker, with the same debounce.
    p.calls.clear();
    p.now = 120000;
    const bool first = t.post(TransportAction::Next);
    const bool second = t.post(TransportAction::Next);
    t.stop();
    check(first && !second && p.calls == "next ", "queued skip runs once");

    // Confirmation sound on the audio thread.
    bridge::Chime chime;
    std::vector<float> block(kBlock * 2, 0.0f);
    chime.process(block.data(), kBlock, 2, 1000);
    check(std::all_of(block.begin(), block.end(), [](float v) { return v == 0; }),
          "silent until asked");
    chime.play(true, 1000);
    float peak = 0;
    size_t audible_blocks = 0;
    g_allocations = 0;
    g_counting = true;
    for (int b = 0; b < 20; ++b) {
        std::fill(block.begin(), block.end(), 0.0f);
        chime.process(block.data(), kBlock, 2, 1000);
        float most = 0;
        for (float v : block) most = std::max(most, std::fabs(v));
        peak = std::max(peak, most);
        audible_blocks += most > 0;
    }
    g_counting = false;
    check(g_allocations == 0, "confirmation sound allocates nothing");
    check(peak > 0.1f && peak <= 0.2001f, "audible at the 40% default volume");
    check(audible_blocks >= 5 && audible_blocks <= 6, "lasts about 120 ms");
    chime.play(true, 1000);
    std::fill(block.begin(), block.end(), 0.0f);
    chime.process(block.data(), kBlock, 2, 5000);
    check(std::all_of(block.begin(), block.end(), [](float v) { return v == 0; }),
          "a stale request stays silent");
    chime.configure(true, 1.0f);
    chime.play(false, 6000);
    std::fill(block.begin(), block.end(), 0.9f);
    chime.process(block.data(), kBlock, 2, 6000);
    check(std::all_of(block.begin(), block.end(),
                      [](float v) { return std::fabs(v) <= 1.0f; }),
          "mixed output stays within full scale");
}

}  // namespace

// Data Out packets of both lengths, car detection, cabin profile, rattle level in
// dB, road reactivity and the whole audio chain through the controller.
void audio_chain_checks(const std::filesystem::path& table) {
    using bridge::DataOutPacket;
    using bridge::parse_dataout_packet;
    auto packet = [](int length, int ordinal, float suspension, float speed) {
        std::vector<char> data(length, 0);
        auto put_i = [&](int offset, int32_t v) { std::memcpy(data.data() + offset, &v, 4); };
        auto put_f = [&](int offset, float v) { std::memcpy(data.data() + offset, &v, 4); };
        put_i(0, 1);
        put_f(32, speed);
        for (int i = 0; i < 4; ++i) put_f(68 + 4 * i, suspension);
        put_i(212, ordinal);
        put_i(216, 3);
        put_i(228, 4);
        return data;
    };
    {
        DataOutPacket sled, dash, other;
        auto a = packet(232, 1387, 0.4f, 20.0f);
        auto b = packet(324, 1387, 0.4f, 20.0f);
        check(parse_dataout_packet(a.data(), 232, sled) && sled.ordinal == 1387 && sled.length == 232,
              "Data Out: a 232 byte Sled packet is read");
        check(parse_dataout_packet(b.data(), 324, dash) && dash.ordinal == 1387 && dash.length == 324,
              "Data Out: a 324 byte Dash packet is read");
        check(std::fabs(sled.speed - 20.0f) < 0.01f && std::fabs(dash.suspension[2] - 0.4f) < 0.01f,
              "Data Out: speed and suspension read the same in both");
        auto c = packet(311, 247, 0.1f, 5.0f);
        check(parse_dataout_packet(c.data(), 311, other) && other.ordinal == 247,
              "Data Out: a 311 byte packet is read too");
        check(!parse_dataout_packet(a.data(), 100, other), "Data Out: a short datagram is rejected");
    }
    const auto dir = std::filesystem::temp_directory_path() / "rattle_test_chain";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    {
        Controller c(dir, false);
        c.load_car_table(table);
        // Setup card inputs: unreadable datagrams, the owner of a busy port.
        c.telemetry_datagram(100, false);
        check(has(c, "\"unparsedLength\":100") && has(c, "\"datagrams\":1") && has(c, "\"lastLength\":100"),
              "Data Out: unreadable datagram length is reported");
        c.telemetry_listening(false, 5302);
        check(has(c, "\"portOwner\":\""), "Data Out: the status carries the owner of a busy port");
        // Car detection: Volvo 850 R, type, year and cabin profile.
        auto p = packet(324, 1387, 0.5f, 20.0f);
        DataOutPacket parsed;
        parse_dataout_packet(p.data(), 324, parsed);
        c.telemetry(parsed);
        check(has(c, "\"name\":\"1997 Volvo 850 R\"") && has(c, "\"year\":1997") &&
                  has(c, "\"type\":\"Retro Saloons\""),
              "car detected with name, year and type");
        check(has(c, "\"cabin\":{\"profile\":\"sedan\"") && has(c, "\"auto\":true"),
              "cabin profile chosen automatically: sedan");
        std::string error;
        check(c.apply_json("{\"cabin\":{\"carProfile\":\"classic\"}}", error) &&
                  has(c, "\"cabin\":{\"profile\":\"classic\"") && has(c, "\"auto\":false"),
              "cabin profile can be overridden per car");
        check(c.apply_json("{\"cabin\":{\"carProfile\":\"auto\"}}", error) &&
                  has(c, "\"cabin\":{\"profile\":\"sedan\""),
              "and returned to automatic");
        check(c.apply_json("{\"haptics\":{\"intensity\":130,\"mode\":\"kicks\",\"gamePriority\":60}}", error) &&
                  has(c, "\"intensity\":130") && has(c, "\"mode\":\"kicks\"") && has(c, "\"gamePriority\":60"),
              "haptics settings are accepted");
        check(!c.apply_json("{\"cabin\":{\"output\":\"nonsense\"}}", error),
              "an unknown output preset is refused");
        c.apply_json("{\"haptics\":{\"mode\":\"all\",\"intensity\":100,\"gamePriority\":80}}", error);

        // Rough road: suspension that jumps about raises the road value.
        for (int i = 0; i < 60; ++i) {
            auto q = packet(324, 1387, (i % 2) ? 0.9f : 0.1f, 20.0f);
            DataOutPacket d;
            parse_dataout_packet(q.data(), 324, d);
            c.telemetry(d);
        }
        const std::string rough = c.status_json();
        const auto at = rough.find("\"road\":");
        const float road = at == std::string::npos ? 0.0f : std::stof(rough.substr(at + 7));
        check(road > 0.5f, "a rough road raises the road value");

        // The whole chain on Avalon-like material: bass hits under a bright bed.
        std::vector<float> music(2 * 48000 * 3);
        for (size_t i = 0; i < music.size() / 2; ++i) {
            const double t = i / 48000.0, beat = std::fmod(t, 0.5);
            const double kick = std::exp(-beat * 9.0) * std::sin(6.283185307 * 52.0 * t);
            const double bed = 0.10 * std::sin(6.283185307 * 440.0 * t) + 0.06 * std::sin(6.283185307 * 2200.0 * t);
            music[2 * i] = music[2 * i + 1] = static_cast<float>(0.55 * kick + bed);
        }
        auto work = music;
        g_allocations = 0;
        g_counting = true;
        for (size_t i = 0; i + 2048 <= work.size(); i += 2048) c.process(&work[i], 1024, 2);
        g_counting = false;
        check(g_allocations == 0, "the whole audio chain allocates nothing");
        {   // The DualSense audio-haptics path in the same chain, and the Feel test kick.
            auto& hook = bridge::haptics::Hook::instance();
            hook.set_path(bridge::haptics::Path::DualSenseAudio);
            hook.start_feel_test();
            auto ds_work = music;
            g_allocations = 0;
            g_counting = true;
            for (size_t i = 0; i + 2048 <= ds_work.size(); i += 2048) c.process(&ds_work[i], 1024, 2);
            g_counting = false;
            check(g_allocations == 0, "the DualSense haptics path and the Feel test kick allocate nothing either");
            float ds_peak = 0;
            for (float v : ds_work) ds_peak = std::max(ds_peak, std::fabs(v));
            check(ds_peak <= 0.85f, "with the Feel test running the radio still stays under the ceiling");
            const std::string view_before = c.status_json();
            c.camera_press();   // a tap during the Feel test: counted as a tap, not a camera change
            const auto view_at = [](const std::string& s) { return s.substr(s.find("\"view\":\"") + 8, 12); };
            check(view_at(c.status_json()) == view_at(view_before),
                  "during the Feel test the camera button is a tap and does not move the tracked camera");
            hook.stop_feel_test();
            hook.set_path(bridge::haptics::Path::Rumble);
        }
        float peak = 0;
        bool finite = true;
        for (float v : work) { peak = std::max(peak, std::fabs(v)); finite = finite && std::isfinite(v); }
        check(finite && peak <= 0.85f, "chain output is finite and below the -1.5 dB ceiling");
        const std::string st = c.status_json();
        const auto db_at = st.find("\"rattleDb\":");
        const float db = db_at == std::string::npos ? -999.0f : std::stof(st.substr(db_at + 11));
        std::printf("  rattle level against the music on bass hits: %.1f dB\n", db);
        check(db > -30.0f && db < 0.0f, "rattle level is audible but well under the music (-30 to 0 dB)");
        // A quieter rattle setting lowers the meter.
        c.apply_json("{\"rattleLevelDb\":-12}", error);
        work = music;
        for (size_t i = 0; i + 2048 <= work.size(); i += 2048) c.process(&work[i], 1024, 2);
        const std::string st2 = c.status_json();
        const auto db2_at = st2.find("\"rattleDb\":");
        const float db2 = std::stof(st2.substr(db2_at + 11));
        check(db2 < db - 6.0f, "rattle level setting moves the meter by about the same number of dB");
        c.apply_json("{\"rattleLevelDb\":6}", error);

        // Rattles hide behind wind at speed.
        auto fast = packet(324, 1387, 0.5f, 70.0f);
        DataOutPacket f;
        parse_dataout_packet(fast.data(), 324, f);
        for (int i = 0; i < 5; ++i) c.telemetry(f);
        work = music;
        for (size_t i = 0; i + 2048 <= work.size(); i += 2048) c.process(&work[i], 1024, 2);
        const std::string st3 = c.status_json();
        const float db3 = std::stof(st3.substr(st3.find("\"rattleDb\":") + 11));
        check(db3 < db - 3.0f, "at high speed wind masking lowers the rattle level");
    }
    std::filesystem::remove_all(dir);
}

// Music keeps playing in menus by default; pausing is opt-in. Files written before
// that change (with "pause" as the built-in default) are switched once.
void testrecorder_checks() {
    namespace fs = std::filesystem;
    const auto dir = fs::temp_directory_path() / "rattle_test_testrec";
    { std::error_code ec; fs::remove_all(dir, ec); }
    fs::create_directories(dir);
    bridge::log::init(dir / "radiox.log", "test");
    {
        bridge::rattle::Controller c(dir, false);
        c.set_test_context([] { return std::string("build=1.0.0-test source=app playing=1 menuPlayback=play"); });
        uint64_t tick = 0;
        auto run = [&](int ticks) { for (int i = 0; i < ticks; ++i) c.testrec_tick(tick++); };
        c.telemetry(packet(true, 247));
        run(11);                       // first tick after driving began: nothing yet for the same state
        c.telemetry(packet(false, 247));
        run(20);                       // menu or pause transition
        c.telemetry(packet(true, 247));
        run(20);                       // back to driving
    }
    bridge::log::shutdown();
    std::ifstream in(dir / "radiox.log");
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    check(text.find("testrec: menu-or-pause build=1.0.0-test source=app playing=1 menuPlayback=play") != std::string::npos,
          "recorder: a line is written on the menu/pause transition with the context");
    check(text.find("testrec: driving") != std::string::npos, "recorder: a line is written when driving resumes");
    for (const char* key : {"controller=", "conn=", "hid=", "path=", "gameApi=", "calls/s=", "levels(avg/peak L,R)[game=",
                            "dataOutPkts/s=", "car=", "cabin=", "camera=", "offsetMs="}) {
        check(text.find(key) != std::string::npos, std::string("recorder: the line has ") + key);
    }
    { std::error_code ec; fs::remove_all(dir, ec); }
}

void menu_playback_checks() {
    bridge::PlaybackOptions fresh;
    check(fresh.menu_playback == "play", "menu music: the default is to keep playing");
    const std::string json = bridge::options_to_json(fresh);
    check(json.find("\"menuPlayback\":\"play\"") != std::string::npos &&
              json.find("\"menuPlaybackMigrated\":true") != std::string::npos,
          "menu music: a fresh settings file says play and records the migration");
    const auto dir = std::filesystem::temp_directory_path() / "rattle_test_menu";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    auto write = [&](const std::string& text) {
        std::ofstream(dir / "options.json", std::ios::binary | std::ios::trunc) << text;
    };
    auto read = [&] {
        std::ifstream f(dir / "options.json", std::ios::binary);
        return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    };
    auto with_menu = [&](const std::string& value, bool marker) {
        std::string text = json;
        const auto at = text.find("\"menuPlayback\":\"play\"");
        text.replace(at, 21, "\"menuPlayback\":\"" + value + "\"");
        if (!marker) {
            const auto m = text.find(",\"menuPlaybackMigrated\":true");
            text.erase(m, std::string(",\"menuPlaybackMigrated\":true").size());
        }
        return text;
    };
    // An old file: pause, no marker.
    write(with_menu("pause", false));
    bridge::PlaybackOptionsStore old_store(dir / "options.json");
    old_store.load();
    check(old_store.snapshot().menu_playback == "play", "menu music: an old file's built-in 'pause' becomes keep playing");
    check(read().find("\"menuPlaybackMigrated\":true") != std::string::npos &&
              read().find("\"menuPlayback\":\"play\"") != std::string::npos,
          "menu music: the migration is recorded in options.json");
    // The player turns pausing back on afterwards: it stays.
    bridge::PlaybackOptions chosen = old_store.snapshot();
    chosen.menu_playback = "pause";
    std::string error;
    check(old_store.update(chosen, &error), "menu music: choosing pause is accepted");
    bridge::PlaybackOptionsStore again(dir / "options.json");
    again.load();
    check(again.snapshot().menu_playback == "pause", "menu music: a later choice of pause survives a restart");
    // A file with the marker and pause is left alone; other values pass through.
    write(with_menu("pause", true));
    bridge::PlaybackOptionsStore marked(dir / "options.json");
    marked.load();
    check(marked.snapshot().menu_playback == "pause", "menu music: pause with the marker is kept");
    write(with_menu("silent", false));
    bridge::PlaybackOptionsStore silent(dir / "options.json");
    silent.load();
    check(silent.snapshot().menu_playback == "silent", "menu music: other values are not touched");
    std::filesystem::remove_all(dir);
}

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);   // keep the output up to a crash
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
    audio_chain_checks(table);
    menu_playback_checks();
    testrecorder_checks();
    chord_checks();
    transport_checks();
    std::printf("%s (%d failed)\n", g_failures ? "FAILED" : "ALL PASSED", g_failures);
    return g_failures ? 1 : 0;
}
