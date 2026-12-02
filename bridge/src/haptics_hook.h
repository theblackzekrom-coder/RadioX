// Merges the radio's bass into the game's XInputSetState calls.
//
// The hook replaces the import-table entry for XInputSetState in the modules
// that use it. The game's call is passed on with the music mixed in; nothing is
// ever written to the controller except through that path (and, for the Feel
// test only, when the game is not calling at all). Any fault puts the original
// function back.

#pragma once

#include "haptics.h"

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace bridge::haptics {

struct Sample {      // one logged merge, for measuring in game
    uint32_t t_ms;
    float game_l, game_r, music_l, music_r, out_l, out_r;
};

class Hook {
public:
    static Hook& instance();

    Settings& settings() { return settings_; }

    // Audio thread: what the music is doing right now.
    void push(const Features& f, uint64_t now_us);
    // Telemetry thread: false while a menu is open or the game is paused.
    void set_driving(bool driving) { driving_.store(driving, std::memory_order_relaxed); }
    void set_safe_mode(bool on);

    // Looks for XInputSetState imports and patches them. Safe to call again and
    // again (late-loaded modules). Returns the number of patched slots overall.
    int scan();
    // Puts every patched slot back. Used on fault, safe mode and unload.
    void restore();

    // Feel test: 10 s of bass sweep and kicks. Needs the game or a thread to call
    // in; if the game does not call within 250 ms the test writes the pad itself.
    void start_feel_test();
    bool feel_test_running() const;
    // Called by the test thread in the DLL; no-op unless a test is running.
    void tick_feel_test_fallback();

    // The merge, exposed for the stand-in test.
    void merge_now(uint16_t game_left, uint16_t game_right, uint16_t& out_left,
                   uint16_t& out_right, uint64_t now_us);

    std::string status_json() const;
    // Tests only: send the merged call to this function instead of XInput's.
    static void set_backend_for_test(void* function);
    std::vector<Sample> recent_samples(size_t count) const;

    // The replacement for XInputSetState (stdcall).
    static unsigned long __stdcall hooked_set_state(unsigned long user, void* vibration);

private:
    Hook() = default;
    void fault(const char* why);
    void log_sample(const Sample& s);

    Settings settings_;
    AlignedQueue queue_;
    Shaper shaper_;
    Features latest_{};
    uint64_t last_audio_us_ = 0;
    std::atomic<bool> driving_{true};
    std::atomic<bool> safe_{false};
    std::atomic<bool> faulted_{false};
    std::atomic<int> patched_{0};
    std::atomic<uint64_t> game_calls_{0};
    std::atomic<uint64_t> last_game_call_us_{0};
    std::atomic<uint64_t> feel_start_us_{0};
    std::atomic<uint16_t> last_game_l_{0}, last_game_r_{0};
    std::atomic<float> out_l_{0}, out_r_{0};
    char fault_[96] = {};

    static constexpr size_t kLog = 256;
    Sample log_[kLog] = {};
    std::atomic<size_t> log_head_{0};

    friend struct HookAccess;
};

}  // namespace bridge::haptics
