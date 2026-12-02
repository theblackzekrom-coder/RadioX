// The DualSense's USB audio endpoint: a 4-channel render device whose channels 3
// and 4 drive the two haptic actuators. Opens it in WASAPI shared mode and feeds it
// from the haptic ring. Channels 1-2 (speaker, headset) are always written as
// silence: nothing of the music is ever sent to the controller's speaker.

#pragma once

#include "haptic_signal.h"

#include <atomic>
#include <string>
#include <thread>

namespace bridge::haptics {

class DualSenseAudio {
public:
    DualSenseAudio() = default;
    ~DualSenseAudio() { stop(); }
    DualSenseAudio(const DualSenseAudio&) = delete;
    DualSenseAudio& operator=(const DualSenseAudio&) = delete;

    // Finds the endpoint and starts the render thread. On failure `error` says why
    // (no endpoint, wrong channel count, blocked by another program...).
    bool start(FloatRing* ring, std::string& error);
    // Stops the thread and releases the endpoint (clean, idempotent).
    void stop();
    bool running() const { return running_.load(std::memory_order_acquire); }
    std::string endpoint_name() const { return name_; }
    // Frames written and times the ring ran dry, for the diagnostic.
    uint64_t frames() const { return frames_.load(); }
    uint64_t underruns() const { return underruns_.load(); }

private:
    void run(FloatRing* ring);

    std::thread thread_;
    std::atomic<bool> running_{false};
    std::atomic<bool> stop_{false};
    std::atomic<uint64_t> frames_{0}, underruns_{0};
    std::string name_;
    std::string startup_error_;
    std::atomic<int> startup_state_{0};  // 0 starting, 1 ok, 2 failed
};

}  // namespace bridge::haptics
