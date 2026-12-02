// Controller haptics: turns the radio's bass into rumble values and merges them
// with the game's own rumble.
//
// Header only so the offline tests can use the exact code that ships. Nothing
// here allocates, locks or calls the system: analyse() runs on the audio thread
// and merge() on whichever thread the game calls XInputSetState from.

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace bridge::haptics {

constexpr float kPi = 3.14159265358979f;

// ---- settings (any thread writes, audio and hook threads read) -----------------

enum class Mode : int { AllBass = 0, KicksOnly = 1 };

struct Settings {
    std::atomic<bool> enabled{true};
    std::atomic<float> intensity{1.0f};       // 0..2
    std::atomic<float> sub_vs_rattle{0.5f};   // 0 = all rattle buzz, 1 = all sub
    std::atomic<int> mode{static_cast<int>(Mode::AllBass)};
    std::atomic<float> game_priority{0.8f};   // 0..1: how much the game ducks the music
    std::atomic<bool> off_in_menus{true};
    std::atomic<bool> kick_on_triggers{false};
    std::atomic<float> kick_mix{1.0f};        // 0..2 weight of kicks
    // Calibration: shifts the haptics against the music, -50..+250 ms, one value
    // per path because the two paths have different delays.
    std::atomic<float> offset_rumble_ms{0.0f};
    std::atomic<float> offset_audio_ms{0.0f};
    std::atomic<bool> dualsense_audio{true};  // allow the DualSense audio path
    std::atomic<float> ds_low_hz{50.0f};      // actuator range
    std::atomic<float> ds_high_hz{300.0f};
};

// Starting estimates of how long after analysis a thump is felt on each path. The
// calibration offset is added to these.
constexpr float kRumbleBaseMs = 60.0f;
constexpr float kAudioBaseMs = 25.0f;
constexpr float kOffsetMinMs = -50.0f;
constexpr float kOffsetMaxMs = 250.0f;

// ---- analysis ----------------------------------------------------------------------

struct Biquad {
    float b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void lowpass(float hz, float q, float rate) {
        const float w = 2 * kPi * hz / rate, c = std::cos(w), alpha = std::sin(w) / (2 * q);
        const float a0 = 1 + alpha;
        b0 = (1 - c) / 2 / a0; b1 = (1 - c) / a0; b2 = b0;
        a1 = -2 * c / a0; a2 = (1 - alpha) / a0;
    }
    void highpass(float hz, float q, float rate) {
        const float w = 2 * kPi * hz / rate, c = std::cos(w), alpha = std::sin(w) / (2 * q);
        const float a0 = 1 + alpha;
        b0 = (1 + c) / 2 / a0; b1 = -(1 + c) / a0; b2 = b0;
        a1 = -2 * c / a0; a2 = (1 - alpha) / a0;
    }
    float run(float x) {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void reset() { z1 = z2 = 0; }
};

// What one audio block says about the bass.
struct Features {
    float sub = 0;    // 0..1 envelope of the ~20-80 Hz band
    float kick = 0;   // 0..1, jumps on a transient and decays over ~100 ms
    float buzz = 0;   // 0..1, supplied by the rattle engine
};

class Analyzer {
public:
    explicit Analyzer(float rate = 48000.0f) { configure(rate); }

    void configure(float rate) {
        rate_ = rate;
        // Two 2nd-order sections each side: 12 dB/oct below 20 Hz, 24 above 80.
        hp_[0].highpass(20.0f, 0.707f, rate); hp_[1] = hp_[0];
        lp_[0].lowpass(80.0f, 0.707f, rate);  lp_[1] = lp_[0];
        attack_ = 1.0f - std::exp(-1.0f / (0.003f * rate));
        release_ = 1.0f - std::exp(-1.0f / (0.120f * rate));
        fast_ = 1.0f - std::exp(-1.0f / (0.004f * rate));
        slow_ = 1.0f - std::exp(-1.0f / (0.150f * rate));
        kick_decay_ = std::exp(-1.0f / (0.090f * rate));
        reset();
    }
    void reset() {
        for (auto& f : hp_) f.reset();
        for (auto& f : lp_) f.reset();
        env_ = fast_env_ = slow_env_ = kick_ = 0;
    }

    // Interleaved float; channels >= 1. Reads the buffer only.
    Features analyse(const float* buffer, size_t frames, int channels) {
        for (size_t i = 0; i < frames; ++i) {
            float x = buffer[i * channels];
            if (channels > 1) x = 0.5f * (x + buffer[i * channels + 1]);
            float v = lp_[1].run(lp_[0].run(hp_[1].run(hp_[0].run(x))));
            const float a = std::fabs(v);
            env_ += (a > env_ ? attack_ : release_) * (a - env_);
            fast_env_ += fast_ * (a - fast_env_);
            slow_env_ += slow_ * (a - slow_env_);
            kick_ *= kick_decay_;
            // A kick: the fast envelope jumps well above the slow one. The value
            // follows the peak of that rise, so it reflects how hard the hit was.
            if (fast_env_ > 2.2f * slow_env_ + 0.02f) {
                kick_ = std::max(kick_, std::min(1.0f, fast_env_ * 2.5f));
            }
        }
        Features f;
        // The band is mostly quiet in music; full scale rarely reaches 0.3.
        f.sub = std::min(1.0f, env_ * 3.2f);
        f.kick = kick_;
        return f;
    }

private:
    float rate_ = 48000.0f;
    std::array<Biquad, 2> hp_{}, lp_{};
    float attack_ = 0, release_ = 0, fast_ = 0, slow_ = 0, kick_decay_ = 0;
    float env_ = 0, fast_env_ = 0, slow_env_ = 0, kick_ = 0;
};

// ---- alignment ---------------------------------------------------------------------
//
// A block analysed at audio time t is heard at t + latency. The motor needs
// `lead` to spin up, so the value is released at t + latency - lead. Fixed size,
// single producer (audio thread) and single consumer (the thread that reads).

class AlignedQueue {
public:
    struct Entry { uint64_t due_us; Features f; };

    void push(uint64_t now_us, const Features& f, float delay_ms) {
        const float delay = std::max(0.0f, delay_ms);
        const size_t h = head_.load(std::memory_order_relaxed);
        ring_[h % kSize] = {now_us + static_cast<uint64_t>(delay * 1000.0f), f};
        head_.store(h + 1, std::memory_order_release);
    }

    // Everything that has come due by now: the newest values, and the largest kick
    // seen on the way so a short thump is not skipped between two reads.
    bool take(uint64_t now_us, Features& out) {
        const size_t h = head_.load(std::memory_order_acquire);
        bool any = false;
        float kick = 0;
        while (tail_ != h) {
            if (h - tail_ > kSize) tail_ = h - kSize;  // fell behind: drop the oldest
            const Entry& e = ring_[tail_ % kSize];
            if (e.due_us > now_us) break;
            out = e.f;
            kick = std::max(kick, e.f.kick);
            any = true;
            ++tail_;
        }
        if (any) out.kick = kick;
        return any;
    }
    void clear() { tail_ = head_.load(std::memory_order_acquire); }

private:
    static constexpr size_t kSize = 512;  // ~5 s of 10 ms blocks
    std::array<Entry, kSize> ring_{};
    std::atomic<size_t> head_{0};
    size_t tail_ = 0;
};

// ---- motors ------------------------------------------------------------------------

struct Motors { float left = 0, right = 0, trigger_left = 0, trigger_right = 0; };  // 0..1

// Music to motor values. ERM motors spin up slowly, so a small lead term
// (pre-emphasis) pushes the first milliseconds harder. `previous` is the last
// output of this function for the same motor.
struct Shaper {
    float prev_left = 0, prev_right = 0;

    Motors shape(const Features& f, const Settings& s) {
        const float gain = s.intensity.load(std::memory_order_relaxed);
        const float balance = s.sub_vs_rattle.load(std::memory_order_relaxed);
        const bool kicks_only = s.mode.load(std::memory_order_relaxed) ==
                                static_cast<int>(Mode::KicksOnly);
        // Heavy motor: the sub band, or only the kicks in "kicks only".
        const float kick_mix = s.kick_mix.load(std::memory_order_relaxed);
        float heavy = kicks_only ? f.kick * kick_mix : std::max(f.sub, f.kick * 0.9f * kick_mix);
        // Light motor: rattle buzz plus a share of the kicks.
        float light = f.buzz + 0.35f * f.kick;
        heavy *= 2.0f * balance;
        light *= 2.0f * (1.0f - balance);
        heavy = std::min(1.0f, heavy * gain);
        light = std::min(1.0f, light * gain);
        // Pre-emphasis: add 60% of any rise since last time.
        const float l = clamp01(heavy + 0.6f * std::max(0.0f, heavy - prev_left));
        const float r = clamp01(light + 0.6f * std::max(0.0f, light - prev_right));
        prev_left = heavy;
        prev_right = light;
        Motors m;
        m.left = l;
        m.right = r;
        if (s.kick_on_triggers.load(std::memory_order_relaxed)) {
            m.trigger_left = m.trigger_right = clamp01(f.kick * gain);
        }
        return m;
    }
    static float clamp01(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }
};

// The game keeps priority on strong events: out = max(game, music * (1 - game * duck)).
inline float merge_motor(float game, float music, float duck) {
    game = std::clamp(game, 0.0f, 1.0f);
    music = std::clamp(music, 0.0f, 1.0f);
    duck = std::clamp(duck, 0.0f, 1.0f);
    return std::max(game, music * (1.0f - game * duck));
}

inline uint16_t to_word(float v) {
    return static_cast<uint16_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 65535.0f));
}
inline float from_word(uint16_t w) { return static_cast<float>(w) / 65535.0f; }
inline float from_byte(uint8_t b) { return static_cast<float>(b) / 255.0f; }

// ---- calibration --------------------------------------------------------------------
//
// The Feel test plays a steady kick at 100 BPM through the radio. Beat k happens
// at beat0 + k * period. "Tap along": the player taps with the kick they feel; the
// median of where the taps fall inside a beat is how long after the audio beat the
// thump should land.

constexpr double kTestBpm = 100.0;
constexpr double kBeatPeriodMs = 60000.0 / kTestBpm;

// Where `t` falls inside a beat, in (-period/2, period/2].
inline double beat_phase_ms(double t_ms, double beat0_ms, double period_ms = kBeatPeriodMs) {
    double d = std::fmod(t_ms - beat0_ms, period_ms);
    if (d <= -period_ms / 2) d += period_ms;
    if (d > period_ms / 2) d -= period_ms;
    return d;
}

// Returns false (leaving `delay_ms`) if fewer than 6 taps, or the taps are all over
// the place (spread above 120 ms).
inline bool tap_delay_ms(const double* taps_ms, int count, double beat0_ms, double& delay_ms,
                         double period_ms = kBeatPeriodMs) {
    if (count < 6 || count > 64) return false;
    std::array<double, 64> d{};
    for (int i = 0; i < count; ++i) d[i] = beat_phase_ms(taps_ms[i], beat0_ms, period_ms);
    std::sort(d.begin(), d.begin() + count);
    const double median = count % 2 ? d[count / 2] : 0.5 * (d[count / 2 - 1] + d[count / 2]);
    std::array<double, 64> dev{};
    for (int i = 0; i < count; ++i) dev[i] = std::fabs(d[i] - median);
    std::sort(dev.begin(), dev.begin() + count);
    const double mad = dev[count / 2];
    if (mad > 120.0) return false;
    delay_ms = median;
    return true;
}

// The offset setting that makes the total delay equal `delay_ms` on a path.
inline float offset_for_delay(double delay_ms, float base_ms) {
    return std::clamp(static_cast<float>(delay_ms) - base_ms, kOffsetMinMs, kOffsetMaxMs);
}

}  // namespace bridge::haptics
