// Offline checks for controller haptics: band envelopes, kick detection, latency
// alignment, the rumble merge, the shaper, and a stand-in "game" that calls
// XInputSetState through its import table so the hook can be proven to merge and
// to restore. No game and no controller needed.

#include "../src/haptics.h"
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
        q.push(1'000'000, f, /*latency*/ 100.0f, /*lead*/ 30.0f);  // due at +70 ms
        Features out;
        check(!q.take(1'060'000, out), "not released before latency minus lead");
        check(q.take(1'071'000, out) && out.kick == 1.0f, "released at latency minus lead");
        Features g; g.kick = 0.9f; Features h; h.kick = 0.1f;
        q.push(2'000'000, g, 50, 0); q.push(2'010'000, h, 50, 0);
        check(q.take(2'100'000, out) && out.kick == 0.9f,
              "a short kick is kept when two blocks come due together");
        q.push(3'000'000, f, 20, 80);  // lead longer than latency: not in the past
        check(q.take(3'000'001, out), "lead beyond latency releases at once");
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
        auto test_f = feel_test(8.0f);
        check(test_f.kick > 0 && feel_test(11.0f).sub == 0, "feel test: kicks after the sweep, silent after 10 s");
    }
    // ---- stand-in game through the import table ------------------------------
    {
        Hook& hook = Hook::instance();
        Hook::set_backend_for_test(reinterpret_cast<void*>(&fake_backend));
        hook.settings().enabled = true;
        hook.settings().off_in_menus = true;
        hook.settings().latency_ms = 0; hook.settings().lead_ms = 0;
        hook.set_driving(true);
        // The test exe imports XInputSetState from the real xinput DLL; scan must
        // find that import and point it at the hook.
        const int patched = hook.scan();
        for (const wchar_t* d : {L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll"})
            std::printf("  (%ls loaded: %s)\n", d, GetModuleHandleW(d) ? "yes" : "no");
        check(patched >= 1, "the hook finds and patches the game's XInputSetState import");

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
        check(hook.status_json().find("\"patched\":0") != std::string::npos, "status shows nothing patched");
    }
    std::printf("%s (%d passed, %d failed)\n", g_fail ? "FAILED" : "ALL PASSED", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
