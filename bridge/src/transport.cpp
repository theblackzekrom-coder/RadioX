#include "transport.h"

#include "guard.h"
#include "log_file.h"

#include <Windows.h>

namespace bridge {

Transport::Transport(std::function<uint64_t()> clock) : clock_(std::move(clock)) {
    if (!clock_) clock_ = [] { return static_cast<uint64_t>(::GetTickCount64()); };
}

Transport::~Transport() { stop(); }

void Transport::set_backend(TransportBackend backend) {
    std::lock_guard lock(run_mutex_);
    backend_ = std::move(backend);
}

std::string Transport::source_id() const {
    std::lock_guard lock(run_mutex_);
    return backend_.source_id ? backend_.source_id() : std::string();
}

bool Transport::is_playing() const {
    std::lock_guard lock(run_mutex_);
    return backend_.is_playing && backend_.is_playing();
}

// Ignored repeats do not extend the window.
bool Transport::accept(TransportAction action) {
    const int index = static_cast<int>(action);
    const uint64_t now = clock_();
    if (accepted_once_[index] && now - accepted_ms_[index] < kDebounceMs) return false;
    accepted_once_[index] = true;
    accepted_ms_[index] = now;
    return true;
}

TransportResult Transport::request(TransportAction action, bool media_key) {
    {
        std::lock_guard lock(queue_mutex_);
        if (!accept(action)) return {true, "ignored"};
    }
    TransportResult result;
    guards::skip.run([&] { result = execute(action, media_key); });
    return result;
}

bool Transport::post(TransportAction action, bool media_key) {
    std::lock_guard lock(queue_mutex_);
    if (stopping_ || !accept(action)) return false;
    if (!thread_.joinable()) thread_ = std::thread([this] { worker(); });
    // Old commands are worthless if the player has stalled.
    if (queue_.size() >= 4) queue_.pop_front();
    queue_.emplace_back(action, media_key);
    queue_cv_.notify_all();
    return true;
}

void Transport::worker() {
    for (;;) {
        std::pair<TransportAction, bool> command;
        {
            std::unique_lock lock(queue_mutex_);
            queue_cv_.wait(lock, [this] { return stopping_ || !queue_.empty(); });
            if (queue_.empty()) return;
            command = queue_.front();
            queue_.pop_front();
        }
        guards::skip.run([&] { execute(command.first, command.second); });
    }
}

void Transport::stop() {
    {
        std::lock_guard lock(queue_mutex_);
        stopping_ = true;
    }
    queue_cv_.notify_all();
    if (thread_.joinable()) thread_.join();
}

TransportResult Transport::execute(TransportAction action, bool media_key) {
    std::lock_guard lock(run_mutex_);
    if (!backend_.source_id) return {};
    TransportResult result;
    if (action == TransportAction::PlayPause) {
        const bool playing = backend_.is_playing();
        if (playing) {
            backend_.pause();
        } else {
            backend_.resume();
        }
        result = {true, playing ? "pause" : "play"};
    } else {
        result = skip(action, media_key);
    }
    log::info(std::string("[transport] ") + backend_.source_id() + ": " +
              result.performed + (media_key ? " (media key)" : ""));
    return result;
}

// Skipping must not unpause a paused player, for instance one the game paused
// for a menu.
TransportResult Transport::skip(TransportAction action, bool media_key) {
    const std::string source = backend_.source_id();
    const bool was_playing = backend_.is_playing();
    const uint64_t now = clock_();
    const bool forward = action == TransportAction::Next;

    TransportResult result;
    if (media_key && backend_.receives_media_keys && backend_.receives_media_keys()) {
        result = {true, "system"};
    } else if (forward) {
        if (backend_.next()) result = {true, "next"};
    } else {
        // More than a few seconds in: back to the start of this track. Just
        // after our own skip or restart the reported position may be stale, and
        // the player is near the start anyway.
        const auto position = backend_.position_ms();
        const bool just_changed =
            changed_source_ == source && now - changed_ms_ <= kRestartAfterMs;
        const bool restart_first =
            !just_changed && position && *position > kRestartAfterMs;
        if (restart_first && backend_.restart()) {
            result = {true, "restart"};
        } else if (backend_.previous()) {
            result = {true, "previous"};
        } else if (!restart_first && backend_.restart()) {
            result = {true, "restart"};  // nothing earlier to go to
        }
    }
    if (!result.ok) return result;

    changed_ms_ = now;
    changed_source_ = source;
    if (!was_playing) backend_.pause();
    chime_.play(forward, now);
    return result;
}

}  // namespace bridge
