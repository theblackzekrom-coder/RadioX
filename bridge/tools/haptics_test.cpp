// Offline checks for controller haptics: band envelopes, kick detection, latency
// alignment, the rumble merge, the shaper, and a stand-in "game" that calls
// XInputSetState through its import table so the hook can be proven to merge and
// to restore. No game and no controller needed.

#include "../src/haptics.h"
#include "../src/controller_detect.h"
#include "../src/haptic_signal.h"
#include "../src/haptics_hook.h"

#include <windows.h>
#include <xinput.h>

#include <cmath>
#include <cstdio>
#include <vector>

using namespace bridge::haptics;

static int g_pass = 0, g_fail = 0;
static void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "pass " : "FAIL ", what);
    ok ? ++g_pass : ++g_fail;
}

static std::vector<float> tone(float hz, float seconds, float amp, float rate = 48000.0f) {
    std::vector<float> v(static_cast<size_t>(seconds * rate) * 2);
    for (size_t i = 0; i < v.size() / 2; ++i) {
        v[2 * i] = v[2 * i + 1] = amp * std::sin(2 * kPi * hz * i / rate);
    }
    return v;
}

static Features run(Analyzer& a, const std::vector<float>& s, size_t block = 480) {
    Features last;
    for (size_t i = 0; i + block * 2 <= s.size(); i += block * 2) last = a.analyse(&s[i], block, 2);
    return last;
}

// The stand-in game: records what XInputSetState really received.
static std::vector<std::pair<WORD, WORD>> g_received;
static DWORD WINAPI fake_backend(DWORD, XINPUT_VIBRATION* v) {
    g_received.push_back({v->wLeftMotorSpeed, v->wRightMotorSpeed});
    return ERROR_SUCCESS;
}

// ---- Windows.Gaming.Input stand-in -----------------------------------------------------
// A fake IGamepad: IInspectable's six methods, then get_Vibration, put_Vibration and
// GetCurrentReading, in a vtable of its own. The "game" calls put_Vibration through it
// exactly as FH5 calls the real one.
static std::vector<WgiVibration> g_wgi_received;
static long __stdcall fake_put(void*, WgiVibration v) { g_wgi_received.push_back(v); return 0; }
static long __stdcall fake_get(void*, WgiVibration*) { return 0; }
static long __stdcall fake_unused(void*) { return 0; }
struct FakePad { void** vtable; };
static void* g_vtable_storage[9] = {
    reinterpret_cast<void*>(&fake_unused), reinterpret_cast<void*>(&fake_unused),
    reinterpret_cast<void*>(&fake_unused), reinterpret_cast<void*>(&fake_unused),
    reinterpret_cast<void*>(&fake_unused), reinterpret_cast<void*>(&fake_unused),
    reinterpret_cast<void*>(&fake_get), reinterpret_cast<void*>(&fake_put),
    reinterpret_cast<void*>(&fake_unused)};
static long game_calls_put(FakePad* pad, WgiVibration v) {
    using Fn = long(__stdcall*)(void*, WgiVibration);
    return reinterpret_cast<Fn>(pad->vtable[7])(pad, v);
}

static bool close_to(double a, double b) { return std::fabs(a - b) < 1e-6; }

static void wgi_and_audio_checks() {
    Hook& hook = Hook::instance();
    hook.settings().enabled = true;
    hook.settings().off_in_menus = true;
    hook.settings().game_priority = 0.8f;
    hook.settings().offset_rumble_ms = kOffsetMinMs;
    hook.set_driving(true);
    hook.set_path(Path::Rumble);
    FakePad pad{g_vtable_storage};
    check(wgi_patch_object(&pad, false) == 0 && pad.vtable[7] == reinterpret_cast<void*>(&fake_put),
          "Windows.Gaming.Input: a vtable outside Windows.Gaming.Input.dll is refused (fails closed)");
    check(wgi_patch_object(&pad, true) == 1, "Windows.Gaming.Input: the put_Vibration slot is patched");
    check(pad.vtable[7] == reinterpret_cast<void*>(&Hook::hooked_put_vibration), "and points at the hook");
    Features f; f.sub = 0.8f; f.kick = 0.9f;
    for (int i = 0; i < 5; ++i) hook.push(f, 0);
    Sleep(25);
    g_wgi_received.clear();
    game_calls_put(&pad, {0.1, 0.0, 0.0, 0.0});
    check(g_wgi_received.size() == 1, "Windows.Gaming.Input: the call reaches the device once");
    check(g_wgi_received[0].left > 0.1 && g_wgi_received[0].left <= 1.0,
          "Windows.Gaming.Input: music is added to a weak game rumble");
    g_wgi_received.clear();
    game_calls_put(&pad, {1.0, 1.0, 0.6, 0.4});
    check(close_to(g_wgi_received[0].left, 1.0) && close_to(g_wgi_received[0].right, 1.0) &&
              close_to(g_wgi_received[0].left_trigger, 0.6) && close_to(g_wgi_received[0].right_trigger, 0.4),
          "Windows.Gaming.Input: a full game rumble and its triggers pass through untouched");
    g_wgi_received.clear();
    game_calls_put(&pad, {0.5, 0.0, 0.3, 0.0});
    check(g_wgi_received[0].left >= 0.5 - 1e-6 && close_to(g_wgi_received[0].left_trigger, 0.3),
          "Windows.Gaming.Input: never below the game's value, game triggers kept");
    hook.set_driving(false);
    g_wgi_received.clear();
    game_calls_put(&pad, {0.0, 0.0, 0.0, 0.0});
    check(g_wgi_received[0].left == 0.0 && g_wgi_received[0].right == 0.0, "Windows.Gaming.Input: silent in menus");
    hook.set_driving(true);
    hook.settings().enabled = false;
    g_wgi_received.clear();
    game_calls_put(&pad, {0.25, 0.75, 0.0, 0.0});
    check(g_wgi_received[0].left == 0.25 && g_wgi_received[0].right == 0.75, "Windows.Gaming.Input: disabled passes values unchanged");
    hook.settings().enabled = true;
    const std::string st = hook.status_json();
    check(st.find("\"gameApi\":\"Windows.Gaming.Input\"") != std::string::npos,
          "the game's API is detected at run time from its first calls");
    check(st.find("\"wgi\":{\"calls\":") != std::string::npos && st.find("\"perSecond\":") != std::string::npos,
          "calls per second are reported per API");
    hook.restore();
    check(pad.vtable[7] == reinterpret_cast<void*>(&fake_put), "restore puts the original put_Vibration back");
    g_wgi_received.clear();
    game_calls_put(&pad, {0.4, 0.4, 0, 0});
    check(g_wgi_received.size() == 1 && g_wgi_received[0].left == 0.4, "after restore the game talks straight to the device");

    // A fault restores the original path and latches.
    wgi_patch_object(&pad, true);
    hook.fault("test fault");
    check(pad.vtable[7] == reinterpret_cast<void*>(&fake_put) && hook.faulted() &&
              hook.status_json().find("\"state\":\"fault\"") != std::string::npos,
          "a fault puts the game's own path back and shows in the status");

    // ---- calibration maths -------------------------------------------------------
    check(std::fabs(beat_phase_ms(650, 0) - 50) < 1e-6 && std::fabs(beat_phase_ms(590, 0) + 10) < 1e-6,
          "calibration: a tap's place inside the 600 ms beat");
    double taps[8], delay = 0;
    for (int i = 0; i < 8; ++i) taps[i] = 1000.0 + i * kBeatPeriodMs + 90.0 + (i % 3 - 1) * 10.0;
    check(tap_delay_ms(taps, 8, 1000.0, delay) && std::fabs(delay - 90.0) < 11.0,
          "tap along: eight taps 90 ms after the beat give a 90 ms delay");
    for (int i = 0; i < 8; ++i) taps[i] = 1000.0 + i * kBeatPeriodMs + (i % 2 ? 250.0 : -250.0);
    check(!tap_delay_ms(taps, 8, 1000.0, delay), "tap along: uneven taps are refused");
    check(!tap_delay_ms(taps, 4, 1000.0, delay), "tap along: fewer than six taps are refused");
    check(offset_for_delay(500, kRumbleBaseMs) == kOffsetMaxMs && offset_for_delay(-100, kRumbleBaseMs) == kOffsetMinMs &&
              std::fabs(offset_for_delay(90, kRumbleBaseMs) - 30.0f) < 1e-3,
          "calibration: the saved offset is clamped to -50..+250 ms");
    {
        Hook& h = Hook::instance();
        h.settings().offset_rumble_ms = 0;
        h.set_path(Path::Rumble);
        const uint64_t t0 = Hook::clock_us();
        h.start_feel_test(t0);
        check(h.feel_test_running(t0 + 1000), "the Feel test runs");
        int found = 0;
        for (int b = 0; b < 40; ++b) {   // 40 blocks of 480 frames = 400 ms
            if (h.beat_in_block(t0 + b * 10000, 480, 48000.0f) >= 0) ++found;
        }
        check(found == 1, "a kick falls in exactly one block per beat (100 BPM)");
        std::string result;
        const double beat0_ms = (t0 | 1) / 1000.0 + 300.0;
        int n = 0;
        for (int i = 0; i < 8; ++i) n = h.add_tap(beat0_ms + i * kBeatPeriodMs + 120.0, result);
        check(n == 8 && result.find("saved") != std::string::npos &&
                  std::fabs(h.settings().offset_rumble_ms.load() - 60.0f) < 3.0f,
              "tap along saves an offset (120 ms felt delay minus the 60 ms base = 60 ms)");
        h.stop_feel_test();
        check(!h.feel_test_running(t0 + 1000), "the Feel test stops");
    }

    // ---- controller detection from HID paths ----------------------------------------------
    {
        bool usb = false;
        check(classify_hid_path(L"HID#VID_054C&PID_0CE6&MI_03#7&abc#{4d1e55b2-f16f-11cf-88cb-001111000030}", usb) == 1 && usb,
              "detection: a DualSense on USB");
        check(classify_hid_path(L"hid#{00001124-0000-1000-8000-00805f9b34fb}_vid&0002054c_pid&0ce6#a&b", usb) == 1 && !usb,
              "detection: a DualSense on Bluetooth");
        check(classify_hid_path(L"hid#vid_054c&pid_0df2#7&x", usb) == 2 && usb, "detection: a DualSense Edge on USB");
        check(classify_hid_path(L"hid#vid_045e&pid_02ff&ig_00#7&x", usb) == 0, "detection: an Xbox/XInput device is not a DualSense");
        check(classify_hid_path(L"hid#vid_054c&pid_09cc#7&x", usb) == 0, "detection: a DualShock 4 is not a DualSense");
        const ControllerInfo here = detect_controllers();
        std::printf("  (this PC: %s, %s, %d XInput slot(s))\n", here.type.c_str(), here.connection.c_str(), here.xinput_slots);
        check(!here.type.empty(), "detection runs on this PC and names what it found");
    }

    // ---- DualSense signal and the fake 4-channel device ----------------------------------
    {
        FloatRing ring;
        Signal sig;
        SignalParams p;
        std::vector<float> music(480 * 2), out(480 * 2);
        auto fill_music = [&](float amp, float hz, size_t block) {
            for (size_t i = 0; i < 480; ++i)
                music[2 * i] = music[2 * i + 1] = amp * std::sin(2 * kPi * hz * (block * 480 + i) / 48000.0f);
        };
        double rms_bass = 0, rms_mid = 0;
        for (size_t b = 0; b < 100; ++b) {
            fill_music(0.5f, 50, b);
            sig.generate(music.data(), 480, 2, 0, 0, p, out.data());
            if (b >= 50) for (size_t i = 0; i < 480; ++i) rms_bass += out[2 * i] * out[2 * i];
        }
        Signal sig2;
        for (size_t b = 0; b < 100; ++b) {
            fill_music(0.5f, 1000, b);
            sig2.generate(music.data(), 480, 2, 0, 0, p, out.data());
            if (b >= 50) for (size_t i = 0; i < 480; ++i) rms_mid += out[2 * i] * out[2 * i];
        }
        check(rms_bass > 100 * rms_mid + 1e-9, "DualSense: bass drives the actuators, 1 kHz does not");
        // Harmonic mapping: a 40 Hz bass note produces energy inside 50-300 Hz.
        Signal sig3;
        std::vector<float> long_out;
        for (size_t b = 0; b < 200; ++b) {
            fill_music(0.6f, 40, b);
            sig3.generate(music.data(), 480, 2, 0, 0, p, out.data());
            for (size_t i = 0; i < 480; ++i) long_out.push_back(out[2 * i]);
        }
        auto goertzel = [&](float hz) {
            double re = 0, im = 0;
            for (size_t i = 24000; i < long_out.size(); ++i) {
                re += long_out[i] * std::cos(2 * kPi * hz * i / 48000.0);
                im += long_out[i] * std::sin(2 * kPi * hz * i / 48000.0);
            }
            return std::sqrt(re * re + im * im);
        };
        check(goertzel(120) > 0.05 * goertzel(40) && goertzel(200) > 0.01 * goertzel(40),
              "DualSense: a 40 Hz note is mapped up with harmonics at 120 and 200 Hz");
        // Hard limiter: loud, extreme settings never exceed the ceiling.
        Signal sig4;
        p.intensity = 2.0f; p.sub_weight = 2.0f; p.kick_weight = 2.0f; p.rattle_weight = 2.0f;
        float peak = 0;
        for (size_t b = 0; b < 200; ++b) {
            fill_music(1.0f, 55, b);
            sig4.generate(music.data(), 480, 2, 1.0f, 1.0f, p, out.data());
            for (float v : out) peak = std::max(peak, std::fabs(v));
        }
        check(peak <= Signal::kLimit + 1e-6f && peak > 0.3f, "DualSense: the hard limiter holds the actuators under the ceiling");
        // The renderer: channels 1-2 are always silent, 3-4 carry the signal.
        std::vector<float> dev(4 * 480);
        for (size_t b = 0; b < 4; ++b) {
            fill_music(0.5f, 50, b);
            sig.generate(music.data(), 480, 2, 0.5f, 0.5f, SignalParams{}, out.data());
            ring.write(out.data(), 960);
        }
        render_dualsense(ring, dev.data(), 480);
        float speaker = 0, haptic = 0;
        for (size_t i = 0; i < 480; ++i) {
            speaker = std::max({speaker, std::fabs(dev[4 * i]), std::fabs(dev[4 * i + 1])});
            haptic = std::max({haptic, std::fabs(dev[4 * i + 2]), std::fabs(dev[4 * i + 3])});
        }
        check(speaker == 0.0f && haptic > 0.0f, "DualSense: speaker channels 1-2 stay silent, haptics on 3-4");
        // An empty ring (underrun) renders silence rather than noise.
        for (int i = 0; i < 4; ++i) render_dualsense(ring, dev.data(), 480);   // the rest, then empty
        float tail = 0;
        for (float v : dev) tail = std::max(tail, std::fabs(v));
        check(tail == 0.0f, "DualSense: an empty ring renders silence");
        // Silence on pause: the gate ramps to zero within ~10 ms.
        Signal sig5;
        SignalParams run;
        for (size_t b = 0; b < 40; ++b) { fill_music(0.6f, 50, b); sig5.generate(music.data(), 480, 2, 0, 0, run, out.data()); }
        SignalParams paused;
        paused.active = false;
        float after = 0;
        for (size_t b = 0; b < 4; ++b) {
            fill_music(0.6f, 50, b + 40);
            sig5.generate(music.data(), 480, 2, 0, 0, paused, out.data());
            if (b >= 1) for (size_t i = 0; i < 480; ++i) after = std::max(after, std::fabs(out[2 * i]));
        }
        check(after < 1e-4f, "DualSense: silent within 20 ms of a pause, menu, safe mode or fault");
        // The game's rumble ducks the haptics.
        Signal sig6;
        SignalParams loud, ducked;
        ducked.game_duck = 0.2f;
        double a = 0, d = 0;
        for (size_t b = 0; b < 100; ++b) {
            fill_music(0.5f, 50, b);
            sig6.generate(music.data(), 480, 2, 0, 0, loud, out.data());
            if (b >= 50) for (size_t i = 0; i < 480; ++i) a += out[2 * i] * out[2 * i];
        }
        Signal sig7;
        for (size_t b = 0; b < 100; ++b) {
            fill_music(0.5f, 50, b);
            sig7.generate(music.data(), 480, 2, 0, 0, ducked, out.data());
            if (b >= 50) for (size_t i = 0; i < 480; ++i) d += out[2 * i] * out[2 * i];
        }
        check(d < 0.2 * a, "DualSense: a strong game rumble steps the haptics back");
        // Timing offset: a 100 ms delay moves the first output by ~4800 samples.
        Signal sig8;
        SignalParams delayed;
        delayed.delay_samples = 4800;
        size_t first = 0;
        bool found = false;
        for (size_t b = 0; b < 30 && !found; ++b) {
            fill_music(0.6f, 50, b);
            sig8.generate(music.data(), 480, 2, 0, 0, delayed, out.data());
            for (size_t i = 0; i < 480 && !found; ++i) if (std::fabs(out[2 * i]) > 0.01f) { first = b * 480 + i; found = true; }
        }
        Signal sig9;
        size_t first0 = 0; found = false;
        for (size_t b = 0; b < 30 && !found; ++b) {
            fill_music(0.6f, 50, b);
            sig9.generate(music.data(), 480, 2, 0, 0, SignalParams{}, out.data());
            for (size_t i = 0; i < 480 && !found; ++i) if (std::fabs(out[2 * i]) > 0.01f) { first0 = b * 480 + i; found = true; }
        }
        check(first > first0 + 4000 && first < first0 + 5600, "DualSense: the timing offset shifts the haptics by that many samples");
    }
}

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    // ---- band envelope --------------------------------------------------------
    {
        Analyzer a; auto bass = run(a, tone(50, 1.0f, 0.5f));
        Analyzer b; auto mid = run(b, tone(1000, 1.0f, 0.5f));
        Analyzer c; auto high_bass = run(c, tone(200, 1.0f, 0.5f));
        check(bass.sub > 0.5f, "a 50 Hz tone drives the sub envelope");
        check(mid.sub < 0.02f && high_bass.sub < 0.15f, "1 kHz and 200 Hz barely move it");
        Analyzer d; auto infra = run(d, tone(8, 1.0f, 0.5f));
        check(infra.sub < 0.25f, "8 Hz below the band is rejected");
        Analyzer e; auto quiet = run(e, tone(50, 1.0f, 0.0f));
        check(quiet.sub == 0, "silence gives zero");
    }
    // ---- kick detection ------------------------------------------------------
    {
        Analyzer a;
        std::vector<float> s = tone(50, 0.6f, 0.04f);  // steady quiet bass
        auto burst = tone(55, 0.08f, 0.8f);
        s.insert(s.end(), burst.begin(), burst.end());
        auto tail = tone(50, 0.3f, 0.04f);
        s.insert(s.end(), tail.begin(), tail.end());
        float peak_kick = 0, steady_kick = 0;
        size_t block = 240;
        for (size_t i = 0; i + block * 2 <= s.size(); i += block * 2) {
            Features f = a.analyse(&s[i], block, 2);
            if (i / 2 < 48000 * 0.55) steady_kick = std::max(steady_kick, f.kick);
            peak_kick = std::max(peak_kick, f.kick);
        }
        check(peak_kick > 0.5f, "a bass hit raises the kick value");
        check(steady_kick < 0.3f, "steady bass is not a kick");
        // Decay: 200 ms after a hit the kick value is mostly gone.
        Analyzer b; auto hit = tone(55, 0.08f, 0.8f); run(b, hit);
        auto quiet = tone(50, 0.25f, 0.0f); auto after = run(b, quiet);
        check(after.kick < 0.2f, "the kick decays within 250 ms");
    }
    // ---- latency alignment ---------------------------------------------------
    {
        AlignedQueue q;
        Features f; f.sub = 0.7f; f.kick = 1.0f;
        q.push(1'000'000, f, /*delay*/ 70.0f);  // due at +70 ms
        Features out;
        check(!q.take(1'060'000, out), "not released before latency minus lead");
        check(q.take(1'071'000, out) && out.kick == 1.0f, "released at latency minus lead");
        Features g; g.kick = 0.9f; Features h; h.kick = 0.1f;
        q.push(2'000'000, g, 50); q.push(2'010'000, h, 50);
        check(q.take(2'100'000, out) && out.kick == 0.9f,
              "a short kick is kept when two blocks come due together");
        q.push(3'000'000, f, -30);  // a negative delay is not in the past
        check(q.take(3'000'001, out), "a zero delay releases at once");
    }
    // ---- merge math ----------------------------------------------------------
    {
        check(std::fabs(merge_motor(0, 0.6f, 0.8f) - 0.6f) < 1e-6, "no game rumble: the music passes");
        check(std::fabs(merge_motor(1.0f, 0.6f, 0.8f) - 1.0f) < 1e-6, "full game rumble wins");
        check(merge_motor(0.5f, 0.6f, 0.8f) >= 0.5f, "never below the game's value");
        check(std::fabs(merge_motor(0.5f, 0.6f, 0.8f) - std::max(0.5f, 0.6f * 0.6f)) < 1e-6,
              "ducking follows max(game, music*(1-game*duck))");
        check(std::fabs(merge_motor(0.5f, 0.6f, 0.0f) - 0.6f) < 1e-6, "duck 0: louder of the two");
        check(merge_motor(2.0f, 3.0f, 5.0f) <= 1.0f && merge_motor(-1, -1, 0.5f) == 0,
              "out-of-range inputs are clamped");
        bool bounded = true;
        for (float g = 0; g <= 1.0f; g += 0.05f)
            for (float m = 0; m <= 1.0f; m += 0.1f) {
                const float o = merge_motor(g, m, 0.9f);
                bounded = bounded && o >= g - 1e-6f && o <= std::max(g, m) + 1e-6f;
            }
        check(bounded, "output is never below the game and never above the louder input");
    }
    // ---- shaper --------------------------------------------------------------
    {
        Settings s; Shaper sh; Features f; f.sub = 0.5f;
        Motors m = sh.shape(f, s);
        check(m.left > m.right, "sub drives the heavy motor, not the light one");
        Features b; b.buzz = 0.5f; Shaper sh2;
        Motors n = sh2.shape(b, s);
        check(n.right > n.left, "rattle buzz drives the light motor");
        Shaper sh3; Features k; k.kick = 1.0f;
        Motors first = sh3.shape(k, s); Motors steady = sh3.shape(k, s);
        check(first.left >= steady.left, "pre-emphasis: the first block is at least as strong");
        s.mode = static_cast<int>(Mode::KicksOnly);
        Shaper sh4; Features subonly; subonly.sub = 0.8f;
        check(sh4.shape(subonly, s).left == 0, "kicks only ignores steady sub");
        s.mode = static_cast<int>(Mode::AllBass); s.intensity = 0.0f;
        Shaper sh5; check(sh5.shape(f, s).left == 0, "intensity 0 is silent");
        s.intensity = 2.0f; s.sub_vs_rattle = 1.0f; Shaper sh6; Features full; full.sub = 1; full.kick = 1;
        Motors big = sh6.shape(full, s);
        check(big.left <= 1.0f && big.right <= 1.0f, "never above full scale");
    }
    // ---- stand-in game through the import table ------------------------------
    {
        Hook& hook = Hook::instance();
        Hook::set_xinput_backend_for_test(reinterpret_cast<void*>(&fake_backend));
        hook.settings().enabled = true;
        hook.settings().off_in_menus = true;
        hook.settings().offset_rumble_ms = kOffsetMinMs;   // 60 - 50 = 10 ms
        hook.set_driving(true);
        // The test exe imports XInputSetState from the real xinput DLL; scan must
        // find that import and point it at the hook.
        const int patched = hook.scan();
        for (const wchar_t* d : {L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll"})
            std::printf("  (%ls loaded: %s)\n", d, GetModuleHandleW(d) ? "yes" : "no");
        check(patched >= 1, "the hook finds and patches the game's XInputSetState import");
        check(hook.status_json().find("\"xinputSlots\":") != std::string::npos, "status reports the XInput slots");

        Features f; f.sub = 0.8f;
        for (int i = 0; i < 5; ++i) hook.push(f, 0);
        Sleep(20);
        XINPUT_VIBRATION game{30000, 0};
        g_received.clear();
        XInputSetState(0, &game);
        check(g_received.size() == 1, "the game's call reaches the controller exactly once");
        check(g_received[0].first > 30000, "the music adds to a weak game rumble");
        game = {65535, 65535};
        g_received.clear();
        XInputSetState(0, &game);
        check(g_received[0].first == 65535 && g_received[0].second == 65535,
              "a full-strength game rumble is passed through untouched");
        game = {0, 0};
        hook.set_driving(false);
        g_received.clear();
        XInputSetState(0, &game);
        check(g_received[0].first == 0 && g_received[0].second == 0, "silent in menus when off in menus");
        hook.set_driving(true);
        hook.settings().enabled = false;
        game = {12345, 6789};
        g_received.clear();
        XInputSetState(0, &game);
        check(g_received[0].first == 12345 && g_received[0].second == 6789,
              "disabled: the game's values pass unchanged");
        hook.settings().enabled = true;
        // A user other than 0 is never touched.
        g_received.clear();
        XInputSetState(1, &game);
        check(g_received[0].first == 12345, "other controller slots are not touched");
        // Fail closed: restore puts the real function back.
        hook.restore();
        g_received.clear();
        XInputSetState(0, &game);
        check(g_received.empty(), "after restore the call no longer goes through the hook");
        check(hook.status_json().find("\"xinputSlots\":0") != std::string::npos, "status shows nothing patched");
    }
    wgi_and_audio_checks();
    {   // The test recorder's pieces
        check(game_controller_ids(L"hid#vid_0e6f&pid_02f1#7&x") == "0e6f:02f1", "recorder: PDP pad ids from a USB path");
        check(game_controller_ids(L"hid#{00001124-0000-1000-8000-00805f9b34fb}_vid&0002054c_pid&0ce6#a&b") == "054c:0ce6",
              "recorder: Bluetooth DualSense ids");
        check(game_controller_ids(L"hid#vid_046a&pid_0023#7&x").empty(), "recorder: a keyboard is not listed");
        static std::vector<std::string> lines;
        lines.clear();
        g_haptics_logger = [](const char* l) { lines.push_back(l); };
        auto& h = Hook::instance();
        h.set_safe_mode(true);
        h.set_safe_mode(false);
        h.start_feel_test();
        h.stop_feel_test();
        h.fault("recorder test");
        g_haptics_logger = nullptr;
        auto has = [&](const char* s) {
            for (auto& l : lines) if (l.find(s) != std::string::npos && l.rfind("testrec:", 0) == 0) return true;
            return false;
        };
        check(has("safe-mode on") && has("safe-mode off"), "recorder: safe mode changes are logged");
        check(has("feel-test start") && has("feel-test stop"), "recorder: the Feel test start and stop are logged");
        check(has("feature-fault"), "recorder: a feature fault is logged");
        const auto snap = h.snapshot();
        check(std::string(snap.state) == "fault" && snap.faulted, "recorder: the snapshot shows the fault");
    }
    std::printf("%s (%d passed, %d failed)\n", g_fail ? "FAILED" : "ALL PASSED", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
