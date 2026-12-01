// Skip, previous and play/pause for the controller chord, hotkeys, media keys
// and dashboard, with one debounce and one definition of "previous".

#pragma once

#include "chime.h"

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

namespace bridge {

enum class TransportAction { Next, Previous, PlayPause };

// What Transport needs from the active source.
struct TransportBackend {
    std::function<std::string()> source_id;
    std::function<bool()> is_playing;
    std::function<std::optional<uint32_t>()> position_ms;
    std::function<bool()> restart;
    std::function<bool()> next;
    std::function<bool()> previous;
    std::function<void()> pause;
    std::function<void()> resume;
    // True if Windows itself delivers the media keys to the active player, so
    // acting on them here as well would skip twice.
    std::function<bool()> receives_media_keys;
};

struct TransportResult {
    bool ok = false;
    // "next", "previous", "restart", "play", "pause", "system" (left to
    // Windows), "ignored" (debounced) or "failed".
    const char* performed = "failed";
};

class Transport {
public:
    static constexpr uint64_t kDebounceMs = 400;
    static constexpr uint32_t kRestartAfterMs = 3000;

    // clock returns milliseconds; the default is the system tick count.
    explicit Transport(std::function<uint64_t()> clock = {});
    ~Transport();
    Transport(const Transport&) = delete;
    Transport& operator=(const Transport&) = delete;

    void set_backend(TransportBackend backend);

    // Runs now, on the calling thread.
    TransportResult request(TransportAction action, bool media_key = false);
    // Queues for the worker thread, so input polling never waits on a player.
    // Returns false if debounced.
    bool post(TransportAction action, bool media_key = false);
    // Waits for queued commands, then ends the worker. Call before the backend's
    // objects are destroyed.
    void stop();

    std::string source_id() const;
    bool is_playing() const;

    Chime& chime() { return chime_; }

private:
    bool accept(TransportAction action);
    TransportResult execute(TransportAction action, bool media_key);
    TransportResult skip(TransportAction action, bool media_key);
    void worker();

    std::function<uint64_t()> clock_;
    Chime chime_;

    mutable std::mutex run_mutex_;  // one command at a time
    TransportBackend backend_;
    uint64_t changed_ms_ = 0;       // last time we changed the track position
    std::string changed_source_;

    std::mutex queue_mutex_;
    std::condition_variable queue_cv_;
    std::deque<std::pair<TransportAction, bool>> queue_;
    uint64_t accepted_ms_[3] = {};
    bool accepted_once_[3] = {};
    bool stopping_ = false;
    std::thread thread_;
};

}  // namespace bridge
