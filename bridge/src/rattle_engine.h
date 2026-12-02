// Car Audio "Bass Rattle": detects bass energy near each emitter's resonance in
// the radio output and mixes a procedural rattle voice back into it.
//
// process() runs on the game's audio thread. It never allocates, locks or makes
// system calls; every setting arrives through atomics.

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace bridge::rattle {

constexpr int kEmitterCount = 8;
constexpr float kSampleRate = 48000.0f;
constexpr float kSweepSeconds = 8.0f;

enum class Channel { Mono, Left, Right };

struct EmitterSpec {
    const char* id;
    const char* name;
    const char* position;      // "rear", "side" or "front"
    Channel input;             // which channel drives the detector
    float pan_left, pan_right;
    float freq_hz;             // resonance
    float q;
    float threshold;           // envelope level (full scale = 1) that starts it
    float decay_ms;            // envelope release time constant
    float color_hz, color_q;   // timbre of the rattle noise
    float exterior_gain;       // camera mix outside the car
};

extern const std::array<EmitterSpec, kEmitterCount> kEmitters;

// Optional recorded layer (mono, 48 kHz). The owner keeps the data alive for as
// long as the engine can run.
struct Sample {
    const float* data = nullptr;
    size_t frames = 0;
};

struct EmitterParams {
    std::atomic<float> freq_hz{50.0f};
    std::atomic<float> q{5.0f};
    std::atomic<float> threshold{0.15f};
    std::atomic<float> decay_ms{150.0f};
    std::atomic<float> level{1.0f};       // user level, 0..2
    std::atomic<bool> muted{false};
    std::atomic<const Sample*> sample{nullptr};
};

class Engine {
public:
    Engine();

    // Settings (any thread).
    EmitterParams& params(int index) { return params_[index]; }
    void set_enabled(bool on) { enabled_.store(on, std::memory_order_relaxed); }
    void set_deadening(float amount01) { deadening_.store(amount01, std::memory_order_relaxed); }
    void set_looseness(float value) { looseness_.store(value, std::memory_order_relaxed); }
    // From Data Out: how rough the road is (0..1, panels rattle more) and how much
    // wind and road noise hides the rattles (0..1, 1 = fully hidden).
    void set_road(float roughness01) { road_.store(roughness01, std::memory_order_relaxed); }
    void set_masking(float masking01) { masking_.store(masking01, std::memory_order_relaxed); }
    // Rattle level against the voices' built-in level, in dB.
    void set_level_db(float db) { level_db_.store(db, std::memory_order_relaxed); }
    // Rattle bus level against the music, in dB (smoothed; -120 when silent).
    float rattle_db() const;
    float level_db() const { return level_db_.load(std::memory_order_relaxed); }
    void set_exterior(bool exterior) { exterior_.store(exterior, std::memory_order_relaxed); }
    void start_test_sweep() { test_requests_.fetch_add(1, std::memory_order_release); }

    bool enabled() const { return enabled_.load(std::memory_order_relaxed); }
    bool exterior() const { return exterior_.load(std::memory_order_relaxed); }
    bool test_active() const {
        return sweep_active_.load(std::memory_order_acquire) ||
               test_requests_.load(std::memory_order_acquire) !=
                   test_handled_.load(std::memory_order_acquire);
    }

    // Audio thread. Interleaved float, `channels` >= 1, modified in place.
    void process(float* buffer, size_t frames, int channels);
    // Audio thread. Call instead of process() while the radio is silent.
    void idle();

    // Current intensity 0..1 and tracked bass frequency of an emitter.
    float activity(int index) const { return activity_[index].load(std::memory_order_relaxed); }
    float frequency(int index) const { return frequency_[index].load(std::memory_order_relaxed); }

private:
    struct Biquad {
        float b0 = 0, b2 = 0, a1 = 0, a2 = 0;  // band-pass: b1 is zero
        float z1 = 0, z2 = 0;
        void bandpass(float hz, float q);
        float run(float x) {
            const float y = b0 * x + z1;
            z1 = -a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
        void reset() { z1 = z2 = 0; }
    };

    struct Voice {
        Biquad detect, color;
        float freq = 0, q = 0, decay = 0, release = 0;
        float envelope = 0, previous = 0;
        float heard = 0;  // recent peak in this band, before any boost
        float intensity = 0, gain = 0;
        float phase = 0, bass_hz = 50.0f;
        float jitter = 0, burst = 1.0f;
        uint32_t since_crossing = 0;
        size_t sample_pos = 0;
        bool sounding = false;
    };

    float random01();
    void reset_voices();

    std::array<EmitterParams, kEmitterCount> params_;
    std::array<Voice, kEmitterCount> voices_;
    // How loud the whole signal runs, to tell real bass from filter leakage.
    float full_peak_ = 0;
    std::array<std::atomic<float>, kEmitterCount> activity_{};
    std::array<std::atomic<float>, kEmitterCount> frequency_{};

    std::atomic<bool> enabled_{false};
    std::atomic<bool> exterior_{false};
    std::atomic<float> deadening_{0.0f};
    std::atomic<float> looseness_{1.0f};
    std::atomic<float> road_{0.0f};
    std::atomic<float> masking_{0.0f};
    std::atomic<float> level_db_{6.0f};
    std::atomic<float> meter_music_{0.0f};
    std::atomic<float> meter_rattle_{0.0f};
    std::atomic<uint32_t> test_requests_{0};
    std::atomic<uint32_t> test_handled_{0};
    std::atomic<bool> sweep_active_{false};

    // Audio-thread state.
    size_t sweep_pos_ = 0;
    size_t tail_frames_ = 0;   // lets rattles ring out after a test
    float sweep_phase_ = 0;
    float lowpass_[2] = {};
    uint32_t rng_ = 0x9E3779B9u;
    bool quiet_ = true;
};

}  // namespace bridge::rattle
