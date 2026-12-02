// Merges the radio's bass into the game's rumble calls.
//
// FH5 rumbles through Windows.Gaming.Input (IGamepad::put_Vibration); it does not
// import XInputSetState at all. Both are hooked with the same merge, so whichever
// a game uses is covered:
//   * XInputSetState: the import-table slots are replaced.
//   * IGamepad::put_Vibration: the slot in the interface's shared vtable.
// The game's call is passed on with the music mixed in. Any fault puts the
// originals back; so do safe mode and unloading.
//
// On the DualSense audio-haptics path the music is not added to the rumble motors;
// the hook only measures the game's rumble so the audio signal can step back.

#pragma once

#include "haptics.h"

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace bridge::haptics {

// Windows.Gaming.Input.GamepadVibration: four doubles, 0..1. Passed by value, which
// on x64 means by hidden pointer, exactly like the real method.
struct WgiVibration { double left, right, left_trigger, right_trigger; };

// Called with a line of text when a game API is seen for the first time.
extern void (*g_haptics_logger)(const char*);

enum class Api : int { XInput = 0, WinGamingInput = 1, Count = 2 };
enum class Path : int { Rumble = 0, DualSenseAudio = 1 };

struct Sample {      // one logged merge, for measuring in game
    uint32_t t_ms;
    float game_l, game_r, music_l, music_r, out_l, out_r;
};

// Calls per second over the last second, from any thread.
class RateCounter {
public:
    void hit(uint64_t now_us) {
        const uint64_t slot = now_us / 100000;
        const size_t i = slot % kSlots;
        if (ids_[i].load(std::memory_order_relaxed) != slot) {
            ids_[i].store(slot, std::memory_order_relaxed);
            counts_[i].store(0, std::memory_order_relaxed);
        }
        counts_[i].fetch_add(1, std::memory_order_relaxed);
        total_.fetch_add(1, std::memory_order_relaxed);
    }
    int per_second(uint64_t now_us) const {
        const uint64_t cur = now_us / 100000;
        int sum = 0;
        for (size_t i = 0; i < kSlots; ++i) {
            const uint64_t id = ids_[i].load(std::memory_order_relaxed);
            if (id <= cur && cur - id < kSlots) sum += counts_[i].load(std::memory_order_relaxed);
        }
        return sum;
    }
    uint64_t total() const { return total_.load(std::memory_order_relaxed); }

private:
    static constexpr size_t kSlots = 10;
    std::atomic<uint64_t> ids_[kSlots] = {};
    std::atomic<int> counts_[kSlots] = {};
    std::atomic<uint64_t> total_{0};
};

class Hook {
public:
    static Hook& instance();

    Settings& settings() { return settings_; }
    const Settings& settings() const { return settings_; }

    // ---- state from the rest of the mod -------------------------------------------
    void set_driving(bool driving) { driving_.store(driving, std::memory_order_relaxed); }
    void set_safe_mode(bool on);
    void set_path(Path path) { path_.store(static_cast<int>(path), std::memory_order_relaxed); }
    Path path() const { return static_cast<Path>(path_.load(std::memory_order_relaxed)); }
    // Whether the haptic output may sound right now (menus, safe mode, faults).
    bool output_allowed(uint64_t now_us = 0) const;
    // 1 when the game is quiet, falling towards 0 as its own rumble grows.
    float game_duck() const { return duck_gain_.load(std::memory_order_relaxed); }
    // Total delay the haptics should have after analysis, on the active path.
    float delay_ms() const;

    // ---- audio thread -------------------------------------------------------------
    void push(const Features& f, uint64_t now_us);   // 0 = take the time now

    // ---- the game's calls ---------------------------------------------------------
    // Values 0..1 for left, right, left trigger, right trigger. Returns the merged
    // values in `out`. Counts the call for the diagnostic.
    void merge(Api api, const float game[4], float out[4], uint64_t now_us);

    // ---- hooks ----------------------------------------------------------------------
    // Finds and patches what the game uses; safe to call again and again (late
    // loaded modules and gamepads). Returns the number of patched places.
    int scan();
    void restore();       // every hook, put back
    int xinput_slots() const { return xinput_patched_.load(); }
    bool wgi_patched() const { return wgi_patched_.load(); }
    int wgi_gamepads() const { return wgi_gamepads_.load(); }
    void fault(const char* why);
    bool faulted() const { return faulted_.load(); }

    // ---- calibration ----------------------------------------------------------------
    // Feel test: a steady kick at 100 BPM through the radio and the controller for
    // up to two minutes. The audio thread asks beat_in_block() for kicks to mix in.
    void start_feel_test(uint64_t now_us = 0);
    void stop_feel_test();
    bool feel_test_running(uint64_t now_us = 0) const;
    // Tap along: record a tap; with 8 taps compute and save the offset.
    // Returns the number of taps so far; `result` is set when it finished.
    int add_tap(double now_ms, std::string& result);
    // Audio thread: the sample offset (within the next `frames`) of a beat that
    // starts in this block, or -1. `block_start_us` is when the block begins.
    int beat_in_block(uint64_t block_start_us, size_t frames, float rate);

    std::string status_json() const;
    // The numbers the test recorder logs (read only).
    struct Snapshot {
        const char* api; int calls_per_second; const char* state; const char* path;
        float game[4], music[4], out[4]; float offset_ms; float last_calibration_ms;
        bool feel_test, safe, faulted;
    };
    Snapshot snapshot() const;
    std::vector<Sample> recent_samples(size_t count) const;

    // Tests only.
    static void set_xinput_backend_for_test(void* function);

    // The replacements.
    static unsigned long __stdcall hooked_xinput_set_state(unsigned long user, void* vibration);
    static long __stdcall hooked_put_vibration(void* self, WgiVibration vibration);

    // Called by the WGI scan code.
    void note_wgi(bool patched, int gamepads) {
        wgi_patched_.store(patched);
        wgi_gamepads_.store(gamepads);
    }
    void note_xinput(int slots) { xinput_patched_.store(slots); }
    static uint64_t clock_us();

private:
    Hook() = default;
    void log_sample(const Sample& s);

    Settings settings_;
    AlignedQueue queue_;
    Shaper shaper_;
    Features latest_{};
    uint64_t last_audio_us_ = 0;
    std::atomic<bool> driving_{true};
    std::atomic<bool> safe_{false};
    std::atomic<bool> faulted_{false};
    std::atomic<int> path_{0};
    std::atomic<int> xinput_patched_{0};
    std::atomic<bool> wgi_patched_{false};
    std::atomic<int> wgi_gamepads_{0};
    std::atomic<float> duck_gain_{1.0f};
    std::atomic<uint64_t> last_call_us_{0};
    RateCounter calls_[2];
    std::atomic<float> game_[4] = {}, music_[4] = {}, out_[4] = {};
    std::atomic<uint64_t> feel_start_us_{0};
    std::atomic<uint64_t> next_beat_us_{0};
    double taps_[16] = {};
    int tap_count_ = 0;
    std::atomic<float> last_calibration_{-999.0f};
    char fault_[96] = {};

    static constexpr size_t kLog = 256;
    Sample log_[kLog] = {};
    std::atomic<size_t> log_head_{0};
};

// The part of the hook that talks to Windows.Gaming.Input (haptics_wgi.cpp).
int wgi_scan(bool any_module_for_test = false);   // returns gamepads seen; patches the vtable
void wgi_restore();
int wgi_patch_object(void* object, bool any_module);  // test entry; 1 on success

}  // namespace bridge::haptics
