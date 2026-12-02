// Car-stereo acoustics for the radio: cabin bass gain, early reflections, a
// factory-style mid scoop, psychoacoustic bass, an amp-style compressor and a
// ceiling that never clips; plus the "through the body" sound for exterior views.
//
// Header only so the offline tests run the shipped code. process() runs on the
// audio thread: no allocation, no locks, no system calls.

#pragma once

#include "haptics.h"  // Biquad and kPi

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <string>
#include <string_view>

namespace bridge::cabin {

using haptics::Biquad;
using haptics::kPi;

// ---- profiles --------------------------------------------------------------------

enum class Profile : int { Coupe, Sedan, Hatch, Truck, Convertible, Classic, Supercar };

struct ProfileSpec {
    const char* id;
    const char* name;
    float bass_db;      // low-shelf gain below ~60 Hz (before the output preset)
    float reflect;      // early reflection level, 0..1
    float room_ms;      // size of the cabin: the longest reflection
    float scoop_db;     // mid dip of a factory system, positive = deeper
    float outside;      // 0..1 how much of the interior sound is the outside world
    float rattle_bias;  // multiplies rattle level: looser cars rattle more
};

inline const ProfileSpec& spec(Profile p) {
    static constexpr ProfileSpec table[] = {
        {"coupe", "Coupe / sports", 7.0f, 0.30f, 6.0f, 2.5f, 0.10f, 1.00f},
        {"sedan", "Sedan", 8.0f, 0.45f, 9.0f, 2.0f, 0.08f, 1.00f},
        {"hatch", "Hatchback", 8.0f, 0.40f, 7.0f, 2.5f, 0.10f, 1.10f},
        {"truck", "Truck / SUV", 9.0f, 0.55f, 11.0f, 2.0f, 0.12f, 1.25f},
        {"convertible", "Convertible", 3.0f, 0.10f, 5.0f, 1.5f, 0.55f, 1.00f},
        {"classic", "Classic / muscle", 6.0f, 0.40f, 8.0f, 3.0f, 0.15f, 1.50f},
        {"supercar", "Supercar", 6.0f, 0.22f, 5.0f, 2.0f, 0.12f, 0.80f},
    };
    return table[static_cast<int>(p)];
}

inline bool contains_word(std::string_view hay, std::string_view needle) {
    auto lower = [](char c) { return static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c); };
    if (needle.size() > hay.size()) return false;
    for (size_t i = 0; i + needle.size() <= hay.size(); ++i) {
        size_t j = 0;
        while (j < needle.size() && lower(hay[i + j]) == lower(needle[j])) ++j;
        if (j == needle.size()) return true;
    }
    return false;
}

// From the car table: the game's car type, the model name and the year.
inline Profile choose_profile(std::string_view type, std::string_view model, int year) {
    for (std::string_view word : {"roadster", "spyder", "spider", "convertible", "cabrio",
                                  "targa", "barchetta", "speedster", "volante", "drophead",
                                  "cabriolet", " gts spyder"}) {
        if (contains_word(model, word)) return Profile::Convertible;
    }
    auto is = [&](std::string_view t) { return contains_word(type, t); };
    if (is("supercar") || is("hypercar") || is("super gt") || type == "GT Cars") return Profile::Supercar;
    if (is("muscle") || is("rods") || is("rare classic") || is("vintage") || is("classic racer") ||
        is("classic rally")) {
        return Profile::Classic;
    }
    if (is("pickup") || is("4x4") || is("utility") || is("van") || is("truck") || is("offroad") ||
        is("buggies") || is("utv") || is("monster")) {
        return Profile::Truck;
    }
    if (is("hatch")) return Profile::Hatch;
    if (is("saloon") || is("cult")) return year < 1975 ? Profile::Classic : Profile::Sedan;
    if (is("rally")) return Profile::Hatch;
    if (year > 0 && year < 1975) return Profile::Classic;
    return Profile::Coupe;
}

// ---- output presets ---------------------------------------------------------------

enum class Output : int { Tv = 0, Headphones = 1, Sub = 2, Shaker = 3 };

struct OutputSpec {
    const char* id;
    const char* name;
    float bass_scale;   // multiplies the cabin's bass gain
    float harmonics;    // psychoacoustic bass amount, 0..1
    float ceiling_db;   // sample-peak ceiling
};

inline const OutputSpec& output_spec(Output o) {
    static constexpr OutputSpec table[] = {
        {"tv", "TV speakers", 1.0f, 0.65f, -1.5f},
        {"headphones", "Headphones", 0.7f, 0.30f, -2.0f},
        {"sub", "Soundbar or speakers with sub", 1.0f, 0.10f, -1.5f},
        {"shaker", "Bass shaker", 0.6f, 0.0f, -1.5f},
    };
    return table[static_cast<int>(o)];
}

// ---- filters ----------------------------------------------------------------------

struct Shelf {
    Biquad f;
    void low_shelf(float hz, float db, float rate) {
        const float A = std::pow(10.0f, db / 40.0f), w = 2 * kPi * hz / rate;
        const float c = std::cos(w), s = std::sin(w), beta = 2.0f * std::sqrt(A) * (s / 2.0f) * 1.4142f / 1.4142f;
        const float a0 = (A + 1) + (A - 1) * c + beta;
        f.b0 = A * ((A + 1) - (A - 1) * c + beta) / a0;
        f.b1 = 2 * A * ((A - 1) - (A + 1) * c) / a0;
        f.b2 = A * ((A + 1) - (A - 1) * c - beta) / a0;
        f.a1 = -2 * ((A - 1) + (A + 1) * c) / a0;
        f.a2 = ((A + 1) + (A - 1) * c - beta) / a0;
    }
    void peak(float hz, float db, float q, float rate) {
        const float A = std::pow(10.0f, db / 40.0f), w = 2 * kPi * hz / rate;
        const float alpha = std::sin(w) / (2 * q), c = std::cos(w);
        const float a0 = 1 + alpha / A;
        f.b0 = (1 + alpha * A) / a0; f.b1 = -2 * c / a0; f.b2 = (1 - alpha * A) / a0;
        f.a1 = -2 * c / a0; f.a2 = (1 - alpha / A) / a0;
    }
    float run(float x) { return f.run(x); }
};

// ---- the processor ----------------------------------------------------------------

struct Settings {
    std::atomic<bool> enabled{true};
    std::atomic<int> output{static_cast<int>(Output::Tv)};
    std::atomic<int> profile{static_cast<int>(Profile::Coupe)};
    std::atomic<bool> aftermarket{false};   // big sub boost, no scoop
    std::atomic<bool> exterior{false};      // camera outside the car
    std::atomic<float> amount{1.0f};        // 0..1.5 overall cabin effect
};

class Processor {
public:
    explicit Processor(float rate = 48000.0f) { configure(rate); }

    void configure(float rate) {
        rate_ = rate;
        for (auto& l : lp_) { l[0].lowpass(420.0f, 0.707f, rate); l[1] = l[0]; }
        for (auto& l : harm_lp_) l.lowpass(90.0f, 0.707f, rate);
        for (auto& l : harm_hp_) l.highpass(110.0f, 0.707f, rate);
        const size_t m = std::min(kMaxDelay, static_cast<size_t>(rate * 0.014f));
        delay_len_ = m;
        smooth_ = 1.0f - std::exp(-1.0f / (0.25f * rate));       // crossfade ~250 ms
        gr_attack_ = 1.0f - std::exp(-1.0f / (0.005f * rate));
        gr_release_ = 1.0f - std::exp(-1.0f / (0.150f * rate));
        reset();
        applied_key_ = -1;
    }
    void reset() {
        for (auto& l : lp_) { l[0].reset(); l[1].reset(); }
        for (auto& l : harm_lp_) l.reset();
        for (auto& l : harm_hp_) l.reset();
        for (auto& s : shelf_) s.f.reset();
        for (auto& s : scoop_) s.f.reset();
        delay_.fill({});
        wpos_ = 0;
        mix_ = 0;
        env_ = 0;
        lim_.reset();
        final_.reset();
    }

    Settings& settings() { return settings_; }
    const Settings& settings() const { return settings_; }

    // Last stage, after the rattles have been mixed in: only the ceiling.
    void finish(float* buffer, size_t frames, int channels) {
        const float ceiling = std::pow(
            10.0f, output_spec(static_cast<Output>(settings_.output.load())).ceiling_db / 20.0f);
        for (size_t i = 0; i < frames; ++i) {
            float* s = buffer + i * channels;
            float a = s[0], b = channels > 1 ? s[1] : s[0];
            final_.run(a, b, ceiling);
            s[0] = a;
            if (channels > 1) s[1] = b;
        }
    }

    // Interleaved float, in place. Safe to call with enabled = false (only the
    // ceiling is applied, so the output never clips either way).
    void process(float* buffer, size_t frames, int channels) {
        if (channels < 1) return;
        const bool on = settings_.enabled.load(std::memory_order_relaxed);
        update_filters();
        const OutputSpec& out = output_spec(static_cast<Output>(settings_.output.load()));
        const float ceiling = std::pow(10.0f, out.ceiling_db / 20.0f);
        const bool exterior = settings_.exterior.load(std::memory_order_relaxed);
        const float target = exterior ? 0.0f : 1.0f;
        const float amount = settings_.amount.load(std::memory_order_relaxed);
        const ProfileSpec& prof = spec(static_cast<Profile>(settings_.profile.load()));
        const float harmonics = out.harmonics * amount;
        const float reflect = prof.reflect * amount * (out.bass_scale < 0.9f ? 0.6f : 1.0f);
        for (size_t i = 0; i < frames; ++i) {
            float* s = buffer + i * channels;
            float x[2] = {s[0], channels > 1 ? s[1] : s[0]};
            float y[2] = {x[0], x[1]};
            if (on) {
                mix_ += smooth_ * (target - mix_);
                for (int c = 0; c < 2; ++c) {
                    // Interior: shelf, scoop, reflections, harmonics.
                    float in = shelf_[c].run(x[c]);
                    in = scoop_[c].run(in);
                    delay_[c][wpos_] = x[c];
                    float refl = 0;
                    for (int t = 0; t < kTaps; ++t) {
                        const size_t d = std::max<size_t>(1, static_cast<size_t>(
                            delay_len_ * kTapPos[t] * (c ? 0.93f : 1.0f)));
                        refl += kTapGain[t] * delay_[c][(wpos_ + kMaxDelay - d) % kMaxDelay];
                    }
                    in += reflect * 0.5f * refl;
                    // Psychoacoustic bass: distort the sub band so the ear hears
                    // harmonics (100-300 Hz) that small speakers can play.
                    const float sub = harm_lp_[c].run(x[c]);
                    const float h = std::tanh(sub * 6.0f) * 0.4f;
                    in += harmonics * harm_hp_[c].run(h) * 0.9f;
                    // Exterior: through the body. Strong low-pass, bass bleeding out.
                    float body = lp_[c][1].run(lp_[c][0].run(x[c]));
                    body *= 0.55f;
                    // The cabin mix keeps a little of the outside in.
                    const float inside = in * (1.0f - prof.outside) + body * prof.outside * 0.8f;
                    y[c] = mix_ * inside + (1.0f - mix_) * body * 1.1f;
                }
                wpos_ = (wpos_ + 1) % kMaxDelay;
                // Amp-style compressor on the linked level.
                const float peak = std::max(std::fabs(y[0]), std::fabs(y[1]));
                env_ += (peak > env_ ? gr_attack_ : gr_release_) * (peak - env_);
                constexpr float kThreshold = 0.35f, kRatio = 3.0f;
                float comp = 1.0f;
                if (env_ > kThreshold) comp = std::pow(env_ / kThreshold, 1.0f / kRatio - 1.0f);
                y[0] *= comp; y[1] *= comp;
            }
            float o0 = y[0], o1 = y[1];
            lim_.run(o0, o1, ceiling);
            s[0] = o0;
            if (channels > 1) s[1] = o1;
        }
    }

private:
    static constexpr size_t kMaxDelay = 1024;
    static constexpr int kTaps = 4;
    static constexpr float kTapPos[kTaps] = {0.30f, 0.52f, 0.77f, 1.00f};
    static constexpr float kTapGain[kTaps] = {0.50f, 0.36f, 0.26f, 0.18f};
    // Lookahead brick-wall limiter: the signal is delayed ~1.3 ms, the gain rides
    // down before a peak arrives and never lets it above the ceiling.
    struct Limiter {
        static constexpr size_t kLook = 64;
        std::array<std::array<float, 2>, kLook> look{};
        size_t pos = 0;
        float gain = 1;
        void reset() { look.fill({}); pos = 0; gain = 1; }
        void run(float& l, float& r, float ceiling) {
            look[pos] = {l, r};
            float need = 1.0f;
            for (size_t k = 0; k < kLook; ++k) {
                const float p = std::max(std::fabs(look[k][0]), std::fabs(look[k][1]));
                if (p > ceiling) need = std::min(need, ceiling / p);
            }
            gain = need < gain ? need : gain + (1.0f - gain) * 0.0004f;
            if (gain > need) gain = need;
            pos = (pos + 1) % kLook;
            l = std::clamp(look[pos][0] * gain, -ceiling, ceiling);
            r = std::clamp(look[pos][1] * gain, -ceiling, ceiling);
        }
    };

    void update_filters() {
        const int key = settings_.profile.load() * 1000 + settings_.output.load() * 10 +
                        (settings_.aftermarket.load() ? 1 : 0) +
                        static_cast<int>(settings_.amount.load() * 100) * 100000;
        if (key == applied_key_) return;
        applied_key_ = key;
        const ProfileSpec& prof = spec(static_cast<Profile>(settings_.profile.load()));
        const OutputSpec& out = output_spec(static_cast<Output>(settings_.output.load()));
        float db = prof.bass_db * out.bass_scale * settings_.amount.load();
        float scoop = prof.scoop_db;
        if (settings_.aftermarket.load()) { db += 6.0f; scoop = 0.0f; }
        db = std::clamp(db, 0.0f, 16.0f);
        // The cabin's gain, up to +10 dB for the factory systems; the aftermarket
        // preset goes beyond that on purpose.
        if (!settings_.aftermarket.load()) db = std::min(db, 10.0f);
        for (auto& s : shelf_) s.low_shelf(60.0f, db, rate_);
        for (auto& s : scoop_) s.peak(1600.0f, -scoop, 0.7f, rate_);
        delay_len_ = std::min(kMaxDelay - 1, static_cast<size_t>(rate_ * prof.room_ms / 1000.0f));
    }

    float rate_ = 48000.0f;
    Settings settings_;
    std::array<std::array<Biquad, 2>, 2> lp_{};
    std::array<Biquad, 2> harm_lp_{}, harm_hp_{};
    std::array<Shelf, 2> shelf_{}, scoop_{};
    std::array<std::array<float, kMaxDelay>, 2> delay_{};
    size_t wpos_ = 0, delay_len_ = 256;
    Limiter lim_, final_;
    float smooth_ = 0, mix_ = 0, env_ = 0, gr_attack_ = 0, gr_release_ = 0;
    int applied_key_ = -1;
};

}  // namespace bridge::cabin
