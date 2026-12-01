// A scripted player for the desktop probe: tracks are numbered, the position
// advances while playing, and nothing outside the process is touched.

#pragma once

#include "../src/audio_source.h"

#include <Windows.h>

#include <chrono>
#include <mutex>
#include <string>

class FakeSource final : public bridge::AudioSource {
public:
    explicit FakeSource(const char* id = "app", const char* name = "Scripted player")
        : id_(id), name_(name) {}
    const char* id() const override { return id_; }
    const char* display_name() const override { return name_; }
    bool is_connected() const override { return true; }
    bool is_playing() const override {
        std::lock_guard lock(mutex_);
        return playing_;
    }
    bridge::SourceTrack last_track() const override {
        std::lock_guard lock(mutex_);
        bridge::SourceTrack track;
        track.uri = "fake:" + std::to_string(number_);
        track.title = "Track " + std::to_string(number_);
        // For looking at how a client draws other scripts.
        wchar_t wide[256] = {};
        const DWORD n = ::GetEnvironmentVariableW(L"RADIOX_FAKE_TITLE", wide, 256);
        if (n > 0 && n < 256) {
            char utf8[1024] = {};
            if (::WideCharToMultiByte(CP_UTF8, 0, wide, -1, utf8, 1024, nullptr, nullptr)) {
                track.title = utf8;
            }
        }
        track.artist = "Scripted player";
        track.duration_ms = 180000;
        return track;
    }
    bridge::SourceCapabilities capabilities() const override {
        return {true, true, true, true, true, false};
    }
    std::optional<uint32_t> current_position_ms() const override {
        std::lock_guard lock(mutex_);
        return position_locked();
    }
    void pause_at_audio_boundary() override {
        std::lock_guard lock(mutex_);
        base_ms_ = position_locked();
        playing_ = false;
    }
    void resume_rewound(uint32_t) override {
        std::lock_guard lock(mutex_);
        if (playing_) return;
        since_ = std::chrono::steady_clock::now();
        playing_ = true;
    }
    bool restart_current_track() override { return jump(0); }
    bool next_track() override { return jump(1); }
    bool previous_track() override { return jump(-1); }
    void set_volume_normalization(bool) override {}
    void set_equalizer(bool, const std::array<float, 5>&) override {}

private:
    uint32_t position_locked() const {
        if (!playing_) return base_ms_;
        return base_ms_ + static_cast<uint32_t>(
            std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - since_).count());
    }
    bool jump(int tracks) {
        std::lock_guard lock(mutex_);
        number_ += tracks;
        base_ms_ = 0;
        since_ = std::chrono::steady_clock::now();
        return true;
    }

    const char* const id_;
    const char* const name_;
    mutable std::mutex mutex_;
    int number_ = 10;
    bool playing_ = false;
    uint32_t base_ms_ = 0;
    std::chrono::steady_clock::time_point since_{};
};
