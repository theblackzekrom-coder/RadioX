// Offline checks for the single-button skip, safe mode, the crash marker,
// fail-closed guards, logging, the debug bundle, LAN access rules and first-run
// defaults (no game required). Exit code 0 = all checks passed.
//
//   safety_test [folder for a sample debug bundle]

#include <winsock2.h>
#include <ws2tcpip.h>

#include "../src/debug_bundle.h"
#include "../src/forza_dataout.h"
#include "../src/guard.h"
#include "../src/input_pump.h"
#include "../src/lan_access.h"
#include "../src/log_file.h"
#include "../src/options.h"
#include "../src/rattle_controller.h"
#include "../src/safety.h"
#include "../src/transport.h"

#include <Windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace bridge;
using namespace bridge::rattle;
namespace fs = std::filesystem;

namespace {

int g_failures = 0;
int g_passes = 0;

void check(bool ok, const std::string& what) {
    std::printf("%s  %s\n", ok ? "pass" : "FAIL", what.c_str());
    ++(ok ? g_passes : g_failures);
}

constexpr uint16_t kDown = 0x0002, kLeft = 0x0004, kRS = 0x0080;

fs::path scratch(const char* name) {
    const auto dir = fs::temp_directory_path() / "sr_safety_test" / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

std::string read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}

bool contains(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}

// One controller polled at chosen times.
struct Pad {
    PressDetector detector;
    SkipOptions skip;
    InputEvents at(uint64_t ms, uint16_t buttons, bool connected = true,
                   bool focused = true) {
        InputSample s;
        s.focused = focused;
        s.time_ms = ms;
        s.pads[0] = buttons;
        s.pad_connected[0] = connected;
        return detector.step(s, skip);
    }
};

void single_button_checks() {
    {
        Pad p;
        p.at(0, 0);
        const auto down = p.at(1000, kLeft);
        check(!down.next && !down.previous, "single: nothing happens on the press");
        const auto up = p.at(1100, 0);
        check(up.next && !up.previous, "single: a tap is next, on release");
        check(!p.at(1110, 0).next, "single: one tap, one event");
        p.at(2000, kLeft);
        check(p.at(2499, 0).next, "single: 499 ms is still next");
        p.at(3000, kLeft);
        const auto half = p.at(3500, 0);
        check(half.previous && !half.next, "single: 500 ms is previous");
        p.at(4000, kLeft);
        const auto still = p.at(6000, kLeft);
        check(!still.next && !still.previous, "single: a long hold waits for release");
        check(p.at(9000, 0).previous, "single: and is previous then");
        p.at(10000, kDown);
        check(!p.at(10100, 0).next, "single: other buttons do nothing");
        p.at(11000, kRS);
        p.at(11050, kRS | kDown);
        const auto chord = p.at(11100, 0);
        check(!chord.next && !chord.previous, "single: the chord is not active");
    }
    {
        Pad p;
        p.at(0, kLeft);
        check(!p.at(100, 0).next, "single: held at the first poll does not count");
        p.at(1000, kLeft);
        p.at(1100, kLeft, true, false);  // focus lost mid-press
        check(!p.at(1200, 0).next, "single: a press interrupted by focus loss is dropped");
        p.at(1900, 0);
        p.at(2000, kLeft);
        const auto gone = p.at(2100, 0, false);  // unplugged
        check(!gone.next && !gone.previous, "single: unplugging is not a release");
        check(!p.at(2200, 0).next, "single: and nothing follows on reconnect");
        p.at(3000, 0, false);
        p.at(3100, kLeft);  // plugged in with the button already down
        check(!p.at(3200, 0).next, "single: held while connecting does not count");
        p.at(4000, kLeft);
        p.skip.pad_button = "DPadDown";  // rebound mid-press
        check(!p.at(4100, 0).next, "single: rebinding mid-press drops it");
        p.at(4200, kDown);
        check(p.at(4300, 0).next, "single: the new button works");
        p.skip.pad_mode = "off";
        p.at(5000, kDown);
        check(!p.at(5100, 0).next, "controller mode off");
        p.skip.pad_mode = "single";
        p.skip.pad_button = "None";
        p.at(6000, kLeft);
        check(!p.at(6100, 0).next, "single: button None does nothing");
    }
    {
        // Steam Input can show one physical controller twice.
        PressDetector d;
        const SkipOptions skip;
        InputSample s;
        s.focused = true;
        s.pad_connected[0] = s.pad_connected[1] = true;
        d.step(s, skip);
        s.pads[0] = s.pads[1] = kLeft;
        s.time_ms = 100;
        d.step(s, skip);
        s.pads[0] = s.pads[1] = 0;
        s.time_ms = 200;
        const auto e = d.step(s, skip);
        check(e.next && !e.previous, "single: a duplicated controller gives one event");
    }
}

void hotkey_checks() {
    const CameraOptions camera;
    const SkipOptions skip;
    PressDetector d;
    auto poll = [&](std::initializer_list<int> keys, bool focused = true) {
        InputSample s;
        s.focused = focused;
        sample_keyboard(s, camera, skip, [&](int code) {
            return std::find(keys.begin(), keys.end(), code) != keys.end();
        });
        return d.step(s, skip);
    };
    constexpr int ctrl = 0x11, shift = 0x10, f12 = 0x7B;
    poll({});
    check(!poll({f12}).panic, "F12 alone is not the safe mode hotkey");
    poll({ctrl});
    check(!poll({ctrl, f12}).panic, "Ctrl+F12 is not either");
    poll({ctrl, shift});
    check(poll({ctrl, shift, f12}).panic, "Ctrl+Shift+F12 is");
    check(!poll({ctrl, shift, f12}).panic, "once per press");
    poll({});
    check(!poll({ctrl, shift, f12}, false).panic, "not without focus");

    auto valid = [&](auto change) {
        SkipOptions s;
        change(s);
        return validate_skip_options(s, camera);
    };
    check(valid([](SkipOptions&) {}), "default bindings are valid");
    check(!valid([](SkipOptions& s) { s.panic_key = "None"; }) &&
              !valid([](SkipOptions& s) { s.panic_key = "P"; }),
          "the safe mode hotkey cannot be removed or be a plain letter");
    check(valid([](SkipOptions& s) { s.panic_key = "Ctrl+Alt+P"; }) &&
              valid([](SkipOptions& s) { s.panic_key = "F8"; }),
          "other safe mode hotkeys are accepted");
    check(!valid([](SkipOptions& s) { s.key_next = "Ctrl+Shift+F12"; }),
          "a skip hotkey cannot be the safe mode hotkey");
    check(!valid([](SkipOptions& s) { s.pad_button = "RB"; }),
          "the single button cannot be the camera button");
    check(!valid([](SkipOptions& s) { s.pad_mode = "double"; }), "unknown mode");
}

void default_checks() {
    const PlaybackOptions options;
    const SkipOptions& skip = options.skip;
    check(skip.pad_mode == "single" && skip.pad_button == "DPadLeft",
          "default controller control: single button, D-pad Left");
    check(skip.pad_modifier == "RS" && skip.pad_next == "DPadDown" &&
              skip.pad_previous == "DPadLeft", "default chord: right stick click");
    check(skip.key_next == "Ctrl+N" && skip.key_previous == "Ctrl+B" && skip.media_keys &&
              skip.sound && skip.panic_key == "Ctrl+Shift+F12", "keyboard defaults");
    check(!options.lan.enabled && options.lan.pin.empty(), "LAN access off by default");
    check(options.camera.key == "Tab" && options.camera.button == "RB", "camera defaults");

    const auto dir = scratch("defaults");
    {
        Controller c(dir, false);
        const std::string status = c.status_json();
        check(contains(status, "\"enabled\":true"), "Bass Rattle on by default");
        check(contains(status, "\"deadening\":45"), "at a moderate level");
        check(contains(status, "\"shake\":false") && !c.screen_shake(),
              "screen shake is experimental and off by default");
        check(contains(status, "\"enabled\":true") && contains(status, "\"haptics\""),
              "controller haptics and cabin settings are reported");
        check(contains(status, "\"cameraMode\":\"auto\""), "camera mix Auto");
        std::string error;
        check(c.apply_json("{\"shake\":true}", error) && c.screen_shake() &&
                  c.apply_json("{\"shake\":false}", error) && !c.screen_shake() &&
                  c.apply_json("{\"shake\":true}", error) && c.screen_shake(),
              "screen shake can be switched on and off");
        std::vector<float> loud(2048), copy;
        for (size_t i = 0; i < 1024; ++i) {
            loud[i * 2] = loud[i * 2 + 1] = static_cast<float>(
                0.8 * std::sin(6.283185307 * 62 * i / 48000.0));
        }
        c.set_suppressed(true);
        copy = loud;
        for (int i = 0; i < 20; ++i) c.process(loud.data(), 1024, 2);
        check(loud == copy, "safe mode: rattle leaves the audio untouched");
        check(!c.enabled() && !c.screen_shake() &&
                  contains(c.status_json(), "\"suppressed\":true"),
              "safe mode: rattle and shake report off");
        c.set_suppressed(false);
        check(c.enabled() && c.screen_shake(), "leaving safe mode restores the settings");
    }
    {
        Controller again(dir, false);
        check(again.screen_shake(), "the shake setting is saved");
    }

    // A file written before the controller modes existed.
    std::string old = options_to_json(options);
    auto replace = [&old](const std::string& find, const std::string& with) {
        const size_t at = old.find(find);
        if (at != std::string::npos) old.replace(at, find.size(), with);
    };
    replace("\"skipPadMode\":\"single\",", "");
    replace("\"skipPadModifier\":\"RS\"", "\"skipPadModifier\":\"LS\"");
    PlaybackOptions migrated;
    check(parse_options_json(old, migrated) && migrated.skip.pad_mode == "single" &&
              migrated.skip.pad_modifier == "RS",
          "an older settings file moves off the left stick");

    PlaybackOptions lan;
    lan.lan = {true, "123456", "0123456789abcdef0123456789abcdef"};
    const std::string shown = options_to_json(lan);
    const std::string saved = options_to_json(lan, true);
    check(!contains(shown, "123456\"") && !contains(shown, "lanToken") &&
              contains(shown, "\"lanAccess\":true"),
          "the API and log form leaves the PIN and token out");
    PlaybackOptions parsed;
    check(parse_options_json(saved, parsed) && parsed.lan.enabled &&
              parsed.lan.pin == "123456" && parsed.lan.token == lan.lan.token,
          "the file keeps them");
    std::string tampered = saved;
    tampered.replace(tampered.find("\"lanAccess\":true"), 16, "\"lanAccess\":\"yes\"");
    check(parse_options_json(tampered, parsed) && !parsed.lan.enabled,
          "anything but true leaves LAN access off");
}

void guard_checks() {
    Guard guard("test");
    int runs = 0;
    check(guard.run([&] { ++runs; }) && !guard.failed(), "guard: normal work runs");
    check(!guard.run([] { throw std::runtime_error("boom"); }) && guard.failed() &&
              contains(guard.error(), "boom"),
          "guard: an exception is caught and recorded");
    check(!guard.run([&] { ++runs; }) && runs == 1, "guard: the feature stays off");
    guard.reset();
    volatile int* volatile nowhere = nullptr;
    check(!guard.run([&] { *nowhere = 1; }) && contains(guard.error(), "0xC0000005"),
          "guard: an access violation is survived");
    guard.reset();
    check(!guard.run([] { throw 5; }) && contains(guard.error(), "unknown"),
          "guard: any thrown value is caught");
    guard.reset();
    Guard inner("inner");
    check(guard.run([&] { inner.run([&] { *nowhere = 1; }); ++runs; }) && inner.failed() &&
              !guard.failed(),
          "guard: a nested failure stays in its own feature");
    auto callback = guarded(guard, [](int value) -> bool { return value > 0; });
    check(callback(1) && !callback(0), "guard: a wrapped callback returns its result");
    auto bad = guarded(guard, [](int) -> bool { throw std::runtime_error("x"); });
    check(bad(1) && guard.failed() && callback(0),
          "guard: a failed callback reports the data as taken");
    bool listed = false;
    for (const auto& state : Guard::all()) listed |= state.name == "inner" && !state.ok;
    check(listed, "guard: failures are listed for the dashboard");
}

void input_pump_checks() {
    SafeMode safety;
    Transport transport([] { return uint64_t{1000}; });
    std::string calls;
    TransportBackend backend;
    backend.source_id = [] { return std::string("tidal"); };
    backend.is_playing = [] { return true; };
    backend.position_ms = [] { return std::optional<uint32_t>(0); };
    backend.restart = [] { return true; };
    backend.next = [&] { calls += "next "; return true; };
    backend.previous = [&] { calls += "previous "; return true; };
    backend.pause = [] {};
    backend.resume = [] {};
    transport.set_backend(backend);

    int reads = 0;
    std::vector<InputSample> script;
    InputPumpDeps deps;
    deps.read = [&](const CameraOptions&, const SkipOptions&) {
        ++reads;
        InputSample s;
        s.focused = true;
        if (!script.empty()) {
            s = script.front();
            script.erase(script.begin());
        }
        return s;
    };
    deps.bindings = [](CameraOptions&, SkipOptions&) {};
    deps.transport = &transport;
    deps.safety = &safety;
    InputPump pump(deps);

    InputSample idle;
    idle.focused = true;
    InputSample panic = idle;
    panic.panic_key = panic.ctrl = panic.shift = true;
    script = {idle, panic};
    pump.tick();
    pump.tick();
    check(safety.active() && safety.reason() == "hotkey", "pump: hotkey enters safe mode");
    const int before = reads;
    for (int i = 0; i < 100; ++i) pump.tick();
    check(reads == before, "pump: safe mode reads no input at all");
    safety.leave();
    InputSample held = idle;
    held.next_key = held.ctrl = true;
    script = {held, idle, held};
    pump.tick();
    transport.stop();
    check(calls.empty(), "pump: a key held while leaving safe mode is not a press");

    // A reader that faults disables input and nothing else.
    guards::input.reset();
    InputPumpDeps broken = deps;
    broken.read = [](const CameraOptions&, const SkipOptions&) -> InputSample {
        throw std::runtime_error("controller driver");
    };
    InputPump bad(broken);
    check(!guards::input.run([&] { bad.tick(); }) && guards::input.failed(),
          "pump: a failing reader switches input off");
    guards::input.reset();
}

void marker_checks() {
    const auto dir = scratch("marker");
    const auto file = dir / "session.state";
    SessionMarker a;
    check(!a.begin(file), "marker: first run is not a crash");
    check(read_file(file) == "running\n", "marker: written at start");
    SessionMarker b;
    check(b.begin(file), "marker: a session left running reads as a crash");
    b.end_clean();
    SessionMarker c;
    check(!c.begin(file), "marker: a clean exit does not");
    c.window_state(false);
    check(read_file(file) == "running\n", "marker: no window yet changes nothing");
    c.window_state(true);
    c.window_state(false);
    check(read_file(file) == "clean\n", "marker: closing the game window counts as clean");
    c.window_state(true);
    check(read_file(file) == "running\n", "marker: a new window means running again");

    SafeMode safety;
    std::vector<bool> seen;
    safety.on_change([&](bool on) { seen.push_back(on); });
    safety.enter("crash");
    safety.enter("hotkey");
    check(safety.active() && safety.reason() == "crash", "safe mode keeps its first reason");
    safety.leave();
    check(!safety.active() && safety.reason().empty() &&
              seen == std::vector<bool>{false, true, false}, "safe mode listener");
}

void log_checks() {
    const auto dir = scratch("logs");
    const auto path = dir / "radiox.log";
    log::init(path, "9.9.9-test", 2000, 3);
    check(contains(read_file(path), "9.9.9-test"), "log: header carries the version");
    for (int i = 0; i < 400; ++i) log::info("line " + std::to_string(i));
    log::shutdown();
    int files = 0;
    uintmax_t largest = 0;
    for (const auto& entry : fs::directory_iterator(dir)) {
        ++files;
        largest = std::max(largest, entry.file_size());
    }
    check(files == 3, "log: keeps the configured number of files");
    check(largest <= 2100, "log: no file passes the size cap");
    check(contains(read_file(path), "line 399") && contains(read_file(path), "9.9.9-test"),
          "log: newest lines are current and rotated files keep the header");
    log::init(path, "next", 2000, 3);
    log::shutdown();
    check(contains(read_file(dir / "radiox.1.log"), "line 399"),
          "log: a new session keeps the previous one");
    log::init({}, "memory only");
    log::info(std::string(10000, 'x'));
    check(log::tail(1).front().size() < 4200, "log: very long lines are cut");
}

void bundle_checks(const fs::path& out_dir) {
    const std::string json =
        "{\"a\":1,\"lanPin\":\"424242\",\"lanToken\": \"deadbeef\",\"b\":2}";
    const std::string clean = redact_options(json);
    check(!contains(clean, "424242") && !contains(clean, "deadbeef") &&
              contains(clean, "\"a\":1") && contains(clean, "\"b\":2"),
          "bundle: PIN and token are redacted");
    const std::vector<std::pair<std::string, std::string>> personal = {
        {"C:\\Users\\Somebody", "%USERPROFILE%"}, {"MYPC-01", "(pc)"}};
    const std::string text = redact_personal(
        "at c:\\users\\somebody\\Music on mypc-01, mail some.one+x@example.co.uk\nok\n",
        personal);
    check(text == "at %USERPROFILE%\\Music on (pc), mail (email)\nok\n",
          "bundle: user folder, PC name and e-mail are redacted");

    const auto mod = scratch("bundle");
    fs::create_directories(mod / "logs");
    fs::create_directories(mod / "librespot-cache");
    std::ofstream(mod / "options.json") << json;
    std::ofstream(mod / "rattle.json") << "{\"enabled\":true}";
    std::ofstream(mod / "logs" / "radiox.log") << "hello log\n";
    std::ofstream(mod / "librespot-cache" / "credentials.json") << "SECRET-CREDENTIAL";
    const std::string zip = build_debug_bundle(mod, "version test\n");
    check(zip.rfind("PK\x03\x04", 0) == 0 && contains(zip, "info.txt") &&
              contains(zip, "logs/radiox.log") && contains(zip, "options.json") &&
              contains(zip, "hello log"), "bundle: zip holds logs, settings and info");
    check(!contains(zip, "424242") && !contains(zip, "SECRET-CREDENTIAL") &&
              !contains(zip, "credentials"), "bundle: no PIN and no credential cache");
    if (!out_dir.empty()) {
        fs::create_directories(out_dir);
        std::ofstream(out_dir / "sample-bundle.zip", std::ios::binary) << zip;
    }
}

void access_checks() {
    check(is_loopback_host("127.0.0.1:8103") && is_loopback_host("localhost") &&
              is_loopback_host("[::1]:8103"), "access: loopback host names");
    check(!is_loopback_host("evil.example:8103") && !is_loopback_host("127.0.0.1.evil.example") &&
              !is_loopback_host("192.168.1.5:8103") && !is_loopback_host(""),
          "access: other host names are not loopback");
    check(is_same_origin("", "x") && is_same_origin("http://127.0.0.1:8103", "127.0.0.1:8103") &&
              !is_same_origin("http://evil.example", "127.0.0.1:8103") &&
              !is_same_origin("null", "127.0.0.1:8103"), "access: origin check");
    check(is_loopback_address("127.0.0.1") && is_loopback_address("::1") &&
              !is_loopback_address("192.168.1.5"), "access: loopback addresses");
    check(cookie_value("a=1; sr_lan=abc; b=2", "sr_lan") == "abc" &&
              cookie_value("xsr_lan=abc", "sr_lan").empty(), "access: cookie parsing");
    const std::string pin = generate_pin(), token = generate_token();
    check(is_valid_pin(pin) && is_valid_token(token) && token != generate_token(),
          "access: generated PIN and token");
    check(!secrets_equal("", "") && !secrets_equal("a", "ab") && secrets_equal("ab", "ab"),
          "access: empty secrets never match");

    uint64_t now = 1000;
    PinGate gate([&] { return now; });
    bool wrong = true;
    for (int i = 0; i < 5; ++i) {
        wrong &= gate.attempt("000000", "123456") == PinGate::Result::Wrong;
    }
    check(wrong, "PIN: five wrong attempts are answered");
    check(gate.attempt("123456", "123456") == PinGate::Result::Locked,
          "PIN: then even the right one waits");
    now += PinGate::kLockMs;
    check(gate.attempt("123456", "123456") == PinGate::Result::Accepted,
          "PIN: accepted after a minute");
}

void dataout_fail_checks() {
    WSADATA wsa{};
    WSAStartup(MAKEWORD(2, 2), &wsa);
    const SOCKET sender = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    for (const bool hard_fault : {false, true}) {
        guards::dataOut.reset();
        ForzaDataOut listener;
        std::atomic<int> packets{0};
        uint16_t port = 0;
        for (uint16_t p = 45300; p < 45340 && !port; ++p) {
            if (listener.start(p, [](float) {},
                               [&](const DataOutPacket&) {
                                   ++packets;
                                   if (hard_fault) {
                                       volatile int* volatile nowhere = nullptr;
                                       *nowhere = 1;
                                   }
                                   throw std::runtime_error("bad packet handler");
                               })) {
                port = p;
            }
        }
        sockaddr_in to{};
        to.sin_family = AF_INET;
        to.sin_port = htons(port);
        to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        char packet[324] = {};
        for (int i = 0; i < 20; ++i) {
            ::sendto(sender, packet, sizeof(packet), 0, reinterpret_cast<sockaddr*>(&to),
                     sizeof(to));
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        listener.stop();
        check(port && packets == 1 && guards::dataOut.failed(),
              std::string("Data Out: ") + (hard_fault ? "a fault" : "an exception") +
                  " switches the listener off and the process carries on");
    }
    guards::dataOut.reset();
    ::closesocket(sender);
    WSACleanup();
}

}  // namespace

int main(int argc, char** argv) {
    const fs::path out_dir = argc > 1 ? argv[1] : "";
    single_button_checks();
    hotkey_checks();
    default_checks();
    guard_checks();
    input_pump_checks();
    marker_checks();
    bundle_checks(out_dir);
    access_checks();
    dataout_fail_checks();
    log_checks();
    std::printf("%s (%d passed, %d failed)\n", g_failures ? "FAILED" : "ALL PASSED",
                g_passes, g_failures);
    return g_failures ? 1 : 0;
}
