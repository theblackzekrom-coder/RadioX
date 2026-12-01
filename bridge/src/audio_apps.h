// What other programs on this PC are doing with audio, for the "Any app"
// source: which ones have an audio session, their window titles, and playback
// commands for players that offer no Windows media session.

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace bridge {

// The target that means "everything this PC plays, except the game".
inline constexpr const char* kAllAudioTarget = "*";

struct AudioApp {
    std::string exe;      // bare file name, e.g. "vlc.exe"
    std::string title;    // its main window's title, if it has one
    bool playing = false; // has an active audio session
};

// Programs with an audio session on any output, playing ones first. The calling
// process and the game are left out.
std::vector<AudioApp> list_audio_apps();

// The main window of a running program: the first visible, titled, top-level
// window of any process with that exe name. Null if there is none.
void* find_app_window(const std::wstring& exe, std::string* title = nullptr);

enum class AppCommand { Play, Pause, Next, Previous };

// Sends one media command (WM_APPCOMMAND) to that window only. This is a
// message to the music program, not keyboard or controller input, and the game
// never receives it. False if the window did not answer.
bool send_app_command(void* window, AppCommand command);

}  // namespace bridge
