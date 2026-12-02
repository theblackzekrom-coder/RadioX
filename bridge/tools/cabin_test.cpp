// Offline checks for the car-stereo acoustics: profile choice, frequency response
// inside and outside, the output presets, the no-clip ceiling and the camera
// cross-fade. Also reports the processor's cost.

#include "../src/cabin.h"

#include <chrono>
#include <cstdio>
#include <random>
#include <vector>

using namespace bridge::cabin;
using bridge::haptics::kPi;

static int g_pass = 0, g_fail = 0;
static void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "pass " : "FAIL ", what);
    ok ? ++g_pass : ++g_fail;
}

static std::vector<float> tone(float hz, float seconds, float amp) {
    std::vector<float> v(static_cast<size_t>(seconds * 48000) * 2);
    for (size_t i = 0; i < v.size() / 2; ++i) v[2 * i] = v[2 * i + 1] = amp * std::sin(2 * kPi * hz * i / 48000.0f);
    return v;
}

static float rms_tail(const std::vector<float>& v) {  // last half second, left channel
    const size_t n = 24000;
    double s = 0;
    for (size_t i = v.size() / 2 - n; i < v.size() / 2; ++i) s += double(v[2 * i]) * v[2 * i];
    return static_cast<float>(std::sqrt(s / n));
}

static float gain_db(Processor& p, float hz, float amp = 0.03f) {
    auto in = tone(hz, 1.5f, amp), out = in;
    p.reset();
    for (size_t i = 0; i + 960 <= out.size(); i += 960) p.process(&out[i], 480, 2);
    return 20.0f * std::log10(rms_tail(out) / rms_tail(in));
}

static float true_peak(const std::vector<float>& v) {  // 4x windowed-sinc estimate
    float peak = 0;
    const int taps = 16;
    for (size_t i = taps; i + taps < v.size() / 2; ++i) {
        for (int ph = 1; ph < 4; ++ph) {
            double acc = 0;
            const double frac = ph / 4.0;
            for (int k = -taps + 1; k <= taps; ++k) {
                const double x = k - frac;
                const double sinc = std::sin(kPi * x) / (kPi * x);
                const double win = 0.5 + 0.5 * std::cos(kPi * x / (taps + 1));
                acc += v[2 * (i + k)] * sinc * win;
            }
            peak = std::max(peak, static_cast<float>(std::fabs(acc)));
        }
        peak = std::max(peak, std::fabs(v[2 * i]));
    }
    return peak;
}

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    // ---- profile choice -------------------------------------------------------
    check(choose_profile("Retro Saloons", "850 R", 1997) == Profile::Sedan, "Volvo 850 R (Retro Saloons) is a sedan");
    check(choose_profile("Modern Sports Cars", "Boxster Spyder", 2016) == Profile::Convertible, "a Spyder is a convertible");
    check(choose_profile("Hypercars", "Valkyrie", 2021) == Profile::Supercar, "hypercars are supercars");
    check(choose_profile("Pickups & 4x4s", "F-150 Raptor", 2017) == Profile::Truck, "pickups are trucks");
    check(choose_profile("Hot Hatch", "Golf GTI", 2018) == Profile::Hatch, "hot hatches are hatches");
    check(choose_profile("Classic Muscle", "Camaro", 1969) == Profile::Classic, "classic muscle is classic");
    check(choose_profile("", "Something", 1960) == Profile::Classic, "an old unknown car is classic");
    check(choose_profile("", "Something", 2015) == Profile::Coupe, "an unknown modern car is a coupe");
    check(spec(Profile::Supercar).rattle_bias < spec(Profile::Classic).rattle_bias, "classics rattle more than supercars");
    check(spec(Profile::Convertible).outside > 0.4f && spec(Profile::Convertible).bass_db < spec(Profile::Sedan).bass_db,
          "a convertible has little cabin gain and lets the outside in");

    // ---- frequency response ----------------------------------------------------
    Processor p;
    p.settings().profile = static_cast<int>(Profile::Sedan);
    p.settings().output = static_cast<int>(Output::Sub);  // no harmonics, to see the shelf
    p.settings().exterior = false;
    {   // let the interior mix settle at 1
        auto warm = tone(100, 3.0f, 0.03f);
        for (size_t i = 0; i + 960 <= warm.size(); i += 960) p.process(&warm[i], 480, 2);
    }
    auto interior_gain = [&](float hz) {
        auto in = tone(hz, 1.5f, 0.03f), out = in;
        for (size_t i = 0; i + 960 <= out.size(); i += 960) p.process(&out[i], 480, 2);
        return 20.0f * std::log10(rms_tail(out) / rms_tail(in));
    };
    const float low = interior_gain(40), mid = interior_gain(400), scoop = interior_gain(1600);
    std::printf("  interior sedan: 40 Hz %+.1f dB, 400 Hz %+.1f dB, 1.6 kHz %+.1f dB\n", low, mid, scoop);
    check(low - mid > 5.0f && low - mid < 11.0f, "interior: bass shelf adds 5 to 11 dB below 60 Hz");
    check(scoop < mid - 1.0f, "interior: the factory mid scoop dips around 1.6 kHz");
    p.settings().aftermarket = true;
    const float after = interior_gain(40);
    check(after > low + 3.0f, "aftermarket preset boosts the sub further");
    p.settings().aftermarket = false;
    p.settings().output = static_cast<int>(Output::Headphones);
    check(interior_gain(40) < low, "headphones use less cabin gain than speakers with a sub");
    p.settings().output = static_cast<int>(Output::Sub);

    // Exterior: let the cross-fade finish first.
    p.settings().exterior = true;
    {
        auto warm = tone(100, 3.0f, 0.03f);
        for (size_t i = 0; i + 960 <= warm.size(); i += 960) p.process(&warm[i], 480, 2);
    }
    auto ext = [&](float hz) {
        auto in = tone(hz, 1.0f, 0.03f), out = in;
        for (size_t i = 0; i + 960 <= out.size(); i += 960) p.process(&out[i], 480, 2);
        return 20.0f * std::log10(rms_tail(out) / rms_tail(in));
    };
    const float e100 = ext(100), e3k = ext(3000), e1k = ext(1000);
    std::printf("  exterior: 100 Hz %+.1f dB, 1 kHz %+.1f dB, 3 kHz %+.1f dB\n", e100, e1k, e3k);
    check(e100 - e3k > 20.0f, "exterior: 3 kHz is at least 20 dB below the bass (through the body)");
    check(e100 - e1k > 8.0f, "exterior: the mids are muffled");
    check(e100 > -8.0f, "exterior: bass still bleeds out");

    // ---- cross-fade -------------------------------------------------------------
    {
        Processor q;
        q.settings().exterior = false;
        q.settings().output = static_cast<int>(Output::Sub);
        auto s = tone(200, 3.0f, 0.2f);
        const size_t half = s.size() / 4 / 960 * 960;  // switch at 0.75 s
        for (size_t i = 0; i + 960 <= s.size(); i += 960) {
            if (i == half) q.settings().exterior = true;
            q.process(&s[i], 480, 2);
        }
        float jump = 0;
        for (size_t i = 1; i < s.size() / 2; ++i) jump = std::max(jump, std::fabs(s[2 * i] - s[2 * (i - 1)]));
        // A 200 Hz sine at 0.2 amplitude steps at most 0.2*2*pi*200/48000 = 0.0052.
        check(jump < 0.05f, "camera switch causes no click (largest sample step stays small)");
        auto window = [&](double t) {
            double acc = 0;
            const size_t a = static_cast<size_t>(t * 48000);
            for (size_t i = a; i < a + 480; ++i) acc += std::fabs(s[2 * i]);
            return acc / 480;
        };
        check(window(0.80) > 0.02 && window(2.8) > 0.02, "audio continues through the switch");
    }

    // ---- never clips -----------------------------------------------------------
    int combos = 0;
    bool clean = true;
    for (int out = 0; out < 4; ++out) {
        for (int prof = 0; prof < 7; ++prof) {
            Processor q;
            q.settings().output = out;
            q.settings().profile = prof;
            q.settings().aftermarket = out == 0;
            std::mt19937 rng(7 + prof);
            std::uniform_real_distribution<float> d(-1.0f, 1.0f);
            auto s = tone(45, 2.0f, 1.4f);  // already over full scale
            for (size_t i = 0; i < s.size(); i += 2) {
                const float n = d(rng) * 0.9f;
                s[i] += n;
                s[i + 1] += n;
            }
            for (size_t i = 0; i + 960 <= s.size(); i += 960) q.process(&s[i], 480, 2);
            const float ceiling = std::pow(10.0f, output_spec(static_cast<Output>(out)).ceiling_db / 20.0f);
            float peak = 0;
            for (float v : s) peak = std::max(peak, std::fabs(v));
            const float tp = true_peak(s);
            ++combos;
            if (peak > ceiling + 1e-5f || tp > 0.995f) {
                std::printf("  output %d profile %d: sample peak %.4f true peak %.4f\n", out, prof, peak, tp);
                clean = false;
            }
        }
    }
    check(clean, "all 28 output/profile combinations stay below the ceiling on overdriven input (sample and 4x true peak)");

    // ---- cost --------------------------------------------------------------------
    {
        Processor q;
        auto s = tone(60, 10.0f, 0.3f);
        const auto t0 = std::chrono::steady_clock::now();
        for (size_t i = 0; i + 960 <= s.size(); i += 960) q.process(&s[i], 480, 2);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        std::printf("  cabin chain: %.1f ms for 10 s of audio = %.2f%% of one core\n", ms, ms / 100.0);
        check(ms < 400.0, "cabin chain costs under 4% of one core");
    }
    std::printf("%s (%d passed, %d failed)\n", g_fail ? "FAILED" : "ALL PASSED", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
