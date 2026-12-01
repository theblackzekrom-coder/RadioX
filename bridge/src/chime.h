// Short confirmation sound for skip commands: two quick notes, rising for next
// and falling for previous. Mixed into the radio output on the audio thread,
// which never allocates, locks or waits here.

#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace bridge {

class Chime {
public:
    static constexpr float kSampleRate = 48000.0f;
    static constexpr size_t kNoteFrames = 2880;   // 60 ms
    static constexpr uint64_t kStaleAfterMs = 1000;

    // Any thread.
    void configure(bool enabled, float volume01) {
        enabled_.store(enabled, std::memory_order_relaxed);
        volume_.store(std::clamp(volume01, 0.0f, 1.0f), std::memory_order_relaxed);
    }
    void play(bool forward, uint64_t now_ms) {
        if (!enabled_.load(std::memory_order_relaxed)) return;
        forward_.store(forward, std::memory_order_relaxed);
        requested_ms_.store(now_ms, std::memory_order_relaxed);
        requests_.fetch_add(1, std::memory_order_release);
    }
    uint32_t requested() const { return requests_.load(std::memory_order_relaxed); }

    // Audio thread. Interleaved float, adds to the first two channels. A request
    // older than a second is dropped so it cannot sound long after the press.
    void process(float* buffer, size_t frames, int channels, uint64_t now_ms) {
        if (!buffer || channels < 1) return;
        const uint32_t requests = requests_.load(std::memory_order_acquire);
        if (requests != handled_) {
            handled_ = requests;
            const uint64_t at = requested_ms_.load(std::memory_order_relaxed);
            if (now_ms - at <= kStaleAfterMs || at > now_ms) {
                position_ = 0;
                phase_ = 0;
                playing_forward_ = forward_.load(std::memory_order_relaxed);
            }
        }
        if (position_ >= 2 * kNoteFrames) return;
        if (!enabled_.load(std::memory_order_relaxed)) {
            position_ = 2 * kNoteFrames;
            return;
        }
        const float volume = volume_.load(std::memory_order_relaxed) * 0.5f;
        const int used = channels < 2 ? 1 : 2;
        for (size_t f = 0; f < frames && position_ < 2 * kNoteFrames; ++f, ++position_) {
            const bool second = position_ >= kNoteFrames;
            const size_t in_note = position_ % kNoteFrames;
            const float hz = (second == playing_forward_) ? 1318.5f : 880.0f;
            // 5 ms attack, 20 ms release: no clicks.
            const float envelope = std::min(
                {1.0f, in_note / 240.0f, (kNoteFrames - in_note) / 960.0f});
            const float value = std::sin(phase_) * envelope * volume;
            phase_ += 6.2831853f * hz / kSampleRate;
            if (phase_ > 6.2831853f) phase_ -= 6.2831853f;
            for (int c = 0; c < used; ++c) {
                float& out = buffer[f * channels + c];
                out = std::clamp(out + value, -1.0f, 1.0f);
            }
        }
    }

private:
    std::atomic<bool> enabled_{true};
    std::atomic<float> volume_{0.4f};
    std::atomic<bool> forward_{true};
    std::atomic<uint64_t> requested_ms_{0};
    std::atomic<uint32_t> requests_{0};
    // Audio-thread state.
    uint32_t handled_ = 0;
    size_t position_ = 2 * kNoteFrames;
    float phase_ = 0;
    bool playing_forward_ = true;
};

}  // namespace bridge
