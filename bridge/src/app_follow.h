// "Auto" mode of the Any app source: which Windows media session to follow, and
// which program to capture for it. Pure logic, so it can be tested with made-up
// sessions.

#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace bridge {

// The target that follows Windows' media sessions.
inline constexpr const char* kAutoTarget = "auto";
inline constexpr const char* kDefaultFavorites =
    "TIDAL.exe,Spotify.exe,chrome.exe,msedge.exe,firefox.exe,brave.exe";
inline constexpr size_t kMaxFavorites = 16;

struct SessionInfo {
    std::string id;         // SourceAppUserModelId
    std::string exe;        // resolved program, empty if unknown
    bool playing = false;
    bool current = false;   // Windows' current session
};

struct ProcessInfo {
    std::string exe;
    std::string app_id;     // AppUserModelId of packaged apps, else empty
};

// Index of the session to follow, or -1. While something is playing only
// playing sessions count, favourites first (in list order), then Windows'
// current one, then the one followed before. While nothing plays (for instance
// paused for a menu) the followed session is kept.
int choose_session(const std::vector<SessionInfo>& sessions,
                   const std::vector<std::string>& favorites,
                   const std::string& previous_id);

// The exe behind a media session id; empty if it cannot be told. audio_exes are
// programs with an audio session and are trusted before other processes.
std::string resolve_session_exe(std::string_view session_id,
                                const std::vector<ProcessInfo>& processes,
                                const std::vector<std::string>& audio_exes);

// A name to show for an exe, such as "Microsoft Edge" for msedge.exe.
std::string app_display_name(std::string_view exe);

// Comma-separated exe names; empty entries and duplicates are dropped.
std::vector<std::string> split_favorites(std::string_view list);
std::string join_favorites(const std::vector<std::string>& favorites);

}  // namespace bridge
