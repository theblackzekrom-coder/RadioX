// Fail closed: work run through a Guard that throws, or faults, is logged and
// its feature switched off for the rest of the session. The game keeps running.
//
// A hardware fault (such as an access violation) is caught too. C++ destructors
// do not run for those, so a lock held at the time stays held; the feature is
// off from then on and is not entered again.

#pragma once

#include <atomic>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace bridge {

class Guard {
public:
    // name must be a string literal.
    explicit Guard(const char* name);
    ~Guard();
    Guard(const Guard&) = delete;
    Guard& operator=(const Guard&) = delete;

    const char* name() const { return name_; }
    bool failed() const { return failed_.load(std::memory_order_acquire); }

    // Runs fn unless this guard already failed. Returns false if it did not run
    // to completion. Does not allocate or log on the success path, so it is
    // usable on the audio thread.
    template <class F>
    bool run(F&& fn) noexcept {
        if (failed()) return false;
        using Fn = std::remove_reference_t<F>;
        return invoke([](void* context) { (*static_cast<Fn*>(context))(); },
                      const_cast<void*>(static_cast<const void*>(&fn)));
    }

    // Marks the feature failed from outside run().
    void fail(const char* why) noexcept;
    void reset() noexcept;  // tests only

    std::string error() const { return failed() ? std::string(error_) : std::string(); }

    // Logs failures that happened where logging was not possible (audio thread).
    static void report_pending();

    struct State {
        std::string name;
        bool ok;
        std::string error;
    };
    static std::vector<State> all();

private:
    bool invoke(void (*fn)(void*), void* context) noexcept;

    const char* name_;
    std::atomic<bool> failed_{false};
    std::atomic<bool> reported_{false};
    char error_[160] = {};
};

// One guard per feature, shared by everything that implements it.
namespace guards {
extern Guard audio;     // the FMOD mixer callback
extern Guard rattle;    // Bass Rattle processing
extern Guard chime;     // skip confirmation sound
extern Guard radio;     // FMOD discovery and playback control
extern Guard metadata;  // track names and radio logo written into the game
extern Guard input;     // keyboard and controller reading
extern Guard skip;      // skip commands
extern Guard dataOut;   // Data Out listener
extern Guard capture;   // Tidal and YouTube Music capture
extern Guard spotify;   // Spotify Connect
extern Guard airplay;   // AirPlay
extern Guard localFiles;
extern Guard onlineRadio;
extern Guard startup;   // mod start-up
extern Guard server;    // dashboard
extern Guard status;    // status sampling
extern Guard hud;       // the Now Playing overlay
}  // namespace guards

// Wraps a callback that another library runs on its own thread. A callback that
// returns bool reports true ("taken") once its feature is off, so the caller
// does not keep retrying.
template <class F>
auto guarded(Guard& guard, F fn) {
    return [&guard, fn = std::move(fn)](auto&&... args) {
        if constexpr (std::is_void_v<std::invoke_result_t<const F&, decltype(args)...>>) {
            guard.run([&] { fn(std::forward<decltype(args)>(args)...); });
        } else {
            bool result = true;
            guard.run([&] { result = fn(std::forward<decltype(args)>(args)...); });
            return result;
        }
    };
}

}  // namespace bridge
