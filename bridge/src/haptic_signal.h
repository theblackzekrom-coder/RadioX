// The DualSense audio-haptics signal: the music's bass turned into a band-limited
// waveform for the controller's two actuators (channels 3 and 4 of its USB audio
// device), and the renderer that fills the 4-channel buffer.
//
// Header only so the offline tests run the shipped code. generate() runs on the
// audio thread (no allocation, no locks); fill() runs on the device's render
// thread and only reads the ring.

#pragma once

#include "haptics.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace bridge::haptics {

constexpr float kDsRate = 48000.0f;

// Single producer (audio thread), single consumer (render thread).
class FloatRing {
public:
    // Stereo frames are written as two floats.
    size_t write(const float* data, size_t floats) {
        const size_t h = head_.load(std::memory_order_relaxed);
        const size_t t = tail_.load(std::memory_order_acquire);
        const size_t room = kSize - (h - t);
        const size_t n = std::min(floats, room);
        for (size_t i = 0; i < n; ++i) buf_[(h + i) % kSize] = data[i];
        head_.store(h + n, std::memory_order_release);
        return n;
    }
    size_t read(float* out, size_t floats) {
        const size_t t = tail_.load(std::memory_order_relaxed);
        const size_t h = head_.load(std::memory_order_acquire);
        const size_t n = std::min(floats, h - t);
        for (size_t i = 0; i < n; ++i) out[i] = buf_[(t + i) % kSize];
        tail_.store(t + n, std::memory_order_release);
        return n;
    }
    size_t available() const { return head_.load(std::memory_order_acquire) - tail_.load(std::memory_order_acquire); }
    void clear() { tail_.store(head_.load(std::memory_order_acquire), std::memory_order_release); }

private:
    static constexpr size_t kSize = 1 << 15;  // 16384 stereo frames, ~340 ms
    std::array<float, kSize> buf_{};
    std::atomic<size_t> head_{0}, tail_{0};
};

struct SignalParams {
    float intensity = 1.0f;     // 0..2
    float sub_weight = 1.0f;    // from the sub/rattle balance and mode
    float kick_weight = 1.0f;
    float rattle_weight = 1.0f;
    float low_hz = 50.0f;       // actuator range
    float high_hz = 300.0f;
    float right_scale = 1.0f;   // camera bias (exterior favours the left/rear)
    float game_duck = 1.0f;     // 1 = the game is silent, 0 = it owns the actuators
    bool active = true;         // false: pause, menu, safe mode, fault
    int delay_samples = 0;      // timing offset from the calibration
};

class Signal {
public:
    // Hard ceiling on the actuator signal, in full scale.
    static constexpr float kLimit = 0.80f;

    Signal() { configure(50.0f, 300.0f); }

    void configure(float low_hz, float high_hz) {
        low_hz = std::clamp(low_hz, 30.0f, 200.0f);
        high_hz = std::clamp(high_hz, low_hz + 40.0f, 500.0f);
        source_hp_.highpass(20.0f, 0.707f, kDsRate);
        source_lp_.lowpass(80.0f, 0.707f, kDsRate);
        range_hp_.highpass(low_hz, 0.707f, kDsRate);
        range_lp_.lowpass(high_hz, 0.707f, kDsRate);
        texture_hp_.highpass(std::max(low_hz * 2.5f, high_hz * 0.55f), 0.707f, kDsRate);
        texture_lp_.lowpass(high_hz, 0.707f, kDsRate);
        low_ = low_hz;
        high_ = high_hz;
    }
    float low_hz() const { return low_; }
    float high_hz() const { return high_; }

    // One block. `music` is interleaved, `channels` >= 1, read only. The result is
    // written to `out` as interleaved stereo (frames * 2 floats) and pushed to the
    // ring by the caller. `kick` and `buzz` come from the analysis of the block.
    void generate(const float* music, size_t frames, int channels, float kick, float buzz,
                  const SignalParams& p, float* out) {
        if (std::fabs(p.low_hz - low_) > 0.5f || std::fabs(p.high_hz - high_) > 0.5f) {
            configure(p.low_hz, p.high_hz);
        }
        const float gate_target = p.active ? 1.0f : 0.0f;
        const float gate_step = 1.0f / (0.010f * kDsRate);  // 10 ms ramp
        if (kick > kick_level_ + 0.15f) {                    // a new kick starts a burst
            kick_level_ = kick;
            burst_ = std::min(1.0f, kick);
            burst_phase_ = 0;
        }
        kick_level_ = std::max(0.0f, kick_level_ - 0.0004f);
        const float burst_hz = std::clamp(std::sqrt(low_ * high_) * 0.6f, 40.0f, 140.0f);
        const float burst_decay = std::exp(-1.0f / (0.075f * kDsRate));
        const size_t d = static_cast<size_t>(std::clamp(p.delay_samples, 0, static_cast<int>(kDelay) - 1));
        for (size_t i = 0; i < frames; ++i) {
            float x = music[i * channels];
            if (channels > 1) x = 0.5f * (x + music[i * channels + 1]);
            const float sub = source_lp_.run(source_hp_.run(x));
            // Harmonic mapping: the shaper adds 3x and 5x of the 20-80 Hz bass,
            // which lands in the actuators' responsive range; the fundamental stays.
            const float shaped = std::tanh(sub * 5.0f) * 0.55f + sub * 0.5f;
            float s = range_lp_.run(range_hp_.run(shaped)) * 3.0f;
            // Kick transient: a short burst at a frequency inside the range.
            burst_phase_ += burst_hz / kDsRate;
            if (burst_phase_ >= 1.0f) burst_phase_ -= 1.0f;
            const float k = burst_ * std::sin(2.0f * kPi * burst_phase_);
            burst_ *= burst_decay;
            // Rattle texture: noise in the upper band, scaled by the buzz.
            rng_ = rng_ * 1664525u + 1013904223u;
            const float n = (static_cast<float>(rng_ >> 8) / 8388608.0f) - 1.0f;
            const float t = texture_lp_.run(texture_hp_.run(n)) * 2.0f * std::min(1.0f, buzz);
            float v = (s * p.sub_weight + k * 0.7f * p.kick_weight + t * 0.5f * p.rattle_weight) *
                      p.intensity * p.game_duck;
            gate_ += std::clamp(gate_target - gate_, -gate_step, gate_step);
            v *= gate_;
            // The timing offset: a delay line, so the thump can be moved live.
            delay_line_[wpos_] = v;
            const float delayed = delay_line_[(wpos_ + kDelay - d) % kDelay];
            wpos_ = (wpos_ + 1) % kDelay;
            // Hard limit: never above kLimit, whatever the settings.
            const float l = kLimit * std::tanh(delayed / kLimit);
            out[2 * i] = l;
            out[2 * i + 1] = l * std::clamp(p.right_scale, 0.0f, 1.0f);
        }
    }

private:
    static constexpr size_t kDelay = 16384;  // up to ~340 ms
    Biquad source_hp_, source_lp_, range_hp_, range_lp_, texture_hp_, texture_lp_;
    float low_ = 50, high_ = 300;
    float kick_level_ = 0, burst_ = 0, burst_phase_ = 0, gate_ = 0;
    uint32_t rng_ = 0x1234567u;
    std::array<float, kDelay> delay_line_{};
    size_t wpos_ = 0;
};

// What the device's render callback calls: 4 interleaved channels. Channels 1-2
// (speaker or headphones) are always silent; 3-4 carry the haptic signal.
inline size_t render_dualsense(FloatRing& ring, float* out, size_t frames, float limit = Signal::kLimit) {
    size_t served = 0;
    float pair[2];
    for (size_t i = 0; i < frames; ++i) {
        float l = 0, r = 0;
        if (ring.read(pair, 2) == 2) {
            l = std::clamp(pair[0], -limit, limit);
            r = std::clamp(pair[1], -limit, limit);
            ++served;
        }
        out[4 * i + 0] = 0.0f;
        out[4 * i + 1] = 0.0f;
        out[4 * i + 2] = l;
        out[4 * i + 3] = r;
    }
    return served;
}

}  // namespace bridge::haptics
