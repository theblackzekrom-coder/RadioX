// Safe mode and the dirty-shutdown marker.
//
// Safe mode switches off Bass Rattle, screen shake and all keyboard and
// controller reading. The panic hotkey enters it, and so does starting after a
// session that did not end cleanly. It lasts until the dashboard leaves it or
// the game is closed.

#pragma once

#include <atomic>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>

namespace bridge {

class SafeMode {
public:
    // Called with the new state, now and on every change. One listener.
    void on_change(std::function<void(bool active)> listener);
    // reason: "hotkey", "crash" or "dashboard".
    void enter(const char* reason);
    void leave();
    bool active() const { return active_.load(std::memory_order_acquire); }
    std::string reason() const;

private:
    std::atomic<bool> active_{false};
    mutable std::mutex mutex_;
    std::string reason_;
    std::function<void(bool)> listener_;
};

// A file that says "running" while the game is up and "clean" after a normal
// exit. Finding "running" at start-up means the last session crashed, hung and
// was killed, or lost power.
//
// A game may end itself without telling its DLLs, so a closed game window also
// counts as a normal exit (see window_state).
class SessionMarker {
public:
    // Reads the previous state, then writes "running". True if the previous
    // session did not end cleanly.
    bool begin(const std::filesystem::path& file);
    // Safe to call from DllMain: no locks, no allocation.
    void end_clean() noexcept;
    // Call regularly with whether the game has a visible window. Losing the
    // last window marks the session clean; a new window marks it running again.
    void window_state(bool has_window) noexcept;

private:
    bool write(const char* text) noexcept;

    wchar_t path_[1024] = {};
    bool had_window_ = false;
    bool window_closed_ = false;
};

// Whether this process owns a visible top-level window.
bool process_has_visible_window() noexcept;

}  // namespace bridge
