// External-app AudioSource: the "Any app" source.
//
// Captures one desktop application's audio through WASAPI process loopback
// (the target process and its children), reads its metadata, artwork and
// playback state from Windows' System Media Transport Controls, and sends
// transport commands back through the same media session.
//
// The target is "auto" (follow Windows' media sessions, favourites first), one
// program, or "*" for everything the PC plays except the game. A pinned program
// without a media session still works: its window title stands in for the track
// and playback commands go to that window.
//
// Capture and media-session handling are adapted from
// g0ldyy/fh6-universal-radio (GPL-3.0), src/sources/external_audio_source.cpp
// and src/sources/external_media_session.cpp. See THIRD_PARTY_NOTICES.md.

#pragma once

#include "audio_source.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace bridge {

class BridgeStateStore;

class ExternalAppSource final : public AudioSource {
public:
    // The native DSP sink. PCM is always 44.1 kHz, stereo, S16LE.
    struct Sink {
        std::function<bool(const int16_t* samples, size_t frames, float gain)>
            feed;
        std::function<size_t()> buffered_bytes;
        std::function<bool()> accepting;
    };

    struct Settings {
        std::string target_exe = "auto";
        // Exact SourceAppUserModelId. Empty = match on the exe name.
        std::string media_session_id;
        uint32_t volume_percent = 100;
        std::string favorites;  // comma-separated exe names, preferred by auto
    };

    // id and display_name must be string literals.
    ExternalAppSource(const char* id, const char* display_name, Sink sink,
                      Settings settings);
    ~ExternalAppSource() override;

    ExternalAppSource(const ExternalAppSource&) = delete;
    ExternalAppSource& operator=(const ExternalAppSource&) = delete;

    void configure(Settings settings);
    void shutdown();

    const char* id() const override { return id_; }
    const char* display_name() const override { return display_name_; }
    std::string app_name() const override;

    bool is_connected() const override;
    bool is_playing() const override;
    SourceTrack last_track() const override;
    SourceCapabilities capabilities() const override {
        // No seek: external players rarely accept absolute positions.
        return {true, true, true, true, true, false};
    }
    std::optional<uint32_t> current_position_ms() const override;
    bool receives_media_keys() const override {
        return windows_current_.load(std::memory_order_acquire);
    }

    // These queue a media-session command and return immediately; they are
    // called from the game-state control loop, which must not block.
    void pause_at_audio_boundary() override;
    void resume_rewound(uint32_t rewind_ms) override;
    bool restart_current_track() override;
    bool next_track() override;
    bool previous_track() override;

    void on_activated() override;
    void on_deactivated() override;
    void set_pcm_enabled(bool enabled) override;

    // The captured stream is already processed by the source app.
    void set_volume_normalization(bool enabled) override { (void)enabled; }
    void set_equalizer(bool enabled,
                       const std::array<float, 5>& bands_db) override {
        (void)enabled;
        (void)bands_db;
    }
    void publish_state(BridgeStateStore& store) const override;

private:
    enum class Command { Pause, Play, Next, Previous, Restart };
    // Audio this recent means "playing" when no media session says so.
    static constexpr uint64_t kAudibleHoldMs = 1500;

    struct Media;  // C++/WinRT state, owned by the media thread.

    void start_media_thread();
    void media_thread_fn();
    void run_command(Media& media, Command command);
    void poll_media(Media& media);
    void clear_media_state_locked();
    // Without a media session: state from the program's window and its audio.
    bool poll_window(const Settings& settings, uint64_t revision,
                     std::vector<std::string>& ids);
    bool enqueue(Command command);

    void start_capture();
    void stop_capture();
    void capture_thread_fn(void* stop_event);
    // Captures one process until it exits, capture fails, or stop is signalled.
    // exclude: capture everything except that process tree.
    void capture_process(uint32_t pid, void* stop_event, bool exclude = false);
    void deliver_pcm(const int16_t* samples, size_t frames);
    void set_capture_error(std::string error);

    void log_info(const std::string& message) const;
    void log_warn(const std::string& message) const;

    const char* const id_;
    const char* const display_name_;
    Sink sink_;
    // Auto mode: the program behind the followed session, guarded by mtx_.
    std::string followed_exe_;
    std::atomic<uint64_t> follow_revision_{0};
    void set_followed_locked(const std::string& exe);

    // The target's media session is the one Windows sends media keys to.
    std::atomic<bool> windows_current_{false};
    mutable std::mutex mtx_;  // everything below up to the thread members
    Settings settings_;
    SourceTrack track_;
    std::string matched_session_;
    std::vector<std::string> sessions_;
    std::string capture_error_;
    std::string media_error_;
    bool session_found_ = false;
    bool can_next_ = false;
    bool can_previous_ = false;
    bool position_known_ = false;
    bool window_control_ = false;  // commands go to the program's window
    uint32_t position_base_ms_ = 0;
    std::chrono::steady_clock::time_point position_sampled_at_{};
    // After a transport command, trust the requested state briefly so a stale
    // media-session poll cannot immediately contradict it.
    std::chrono::steady_clock::time_point playing_hold_until_{};

    std::mutex lifecycle_mtx_;  // thread start/stop
    std::thread media_thread_;
    std::thread capture_thread_;
    void* capture_stop_event_ = nullptr;

    std::mutex command_mtx_;
    std::condition_variable command_cv_;
    std::deque<Command> commands_;
    // True whenever no media thread is accepting commands, so a pause sent to
    // a never-activated source is dropped rather than replayed later.
    bool media_stop_ = true;

    std::atomic<bool> active_{false};
    std::atomic<bool> pcm_enabled_{false};
    std::atomic<bool> playing_{false};
    std::atomic<bool> app_running_{false};
    std::atomic<bool> capturing_{false};
    std::atomic<float> gain_{1.0f};
    std::atomic<uint64_t> last_audible_ms_{0};
    std::atomic<uint64_t> settings_revision_{0};

    // Capture-thread-only jitter buffer.
    std::vector<int16_t> staging_;
    std::chrono::steady_clock::time_point last_packet_at_{};
};

} // namespace bridge
