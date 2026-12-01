// A pretend music player for the "Any app" test: a window titled like a track,
// a very quiet tone, no Windows media session. It obeys WM_APPCOMMAND and
// appends each command to the log file given as the first argument. The second
// argument is how many seconds to run. The window never takes focus.

#include <Windows.h>
#include <mmsystem.h>

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "user32.lib")

namespace {

std::wstring g_log;
int g_track = 10;
bool g_playing = true;
HWAVEOUT g_out = nullptr;

void note(const char* what) {
    FILE* file = nullptr;
    if (_wfopen_s(&file, g_log.c_str(), L"ab") == 0 && file) {
        std::fprintf(file, "%s track=%d\n", what, g_track);
        std::fclose(file);
    }
}

void retitle(HWND window) {
    const std::wstring title = L"Test Artist - Song " + std::to_wstring(g_track);
    ::SetWindowTextW(window, title.c_str());
}

LRESULT CALLBACK handle(HWND window, UINT message, WPARAM wide, LPARAM longer) {
    if (message == WM_APPCOMMAND) {
        switch (GET_APPCOMMAND_LPARAM(longer)) {
            case APPCOMMAND_MEDIA_NEXTTRACK: ++g_track; note("next"); break;
            case APPCOMMAND_MEDIA_PREVIOUSTRACK: --g_track; note("previous"); break;
            case APPCOMMAND_MEDIA_PAUSE:
                g_playing = false;
                waveOutPause(g_out);
                note("pause");
                break;
            case APPCOMMAND_MEDIA_PLAY:
                g_playing = true;
                waveOutRestart(g_out);
                note("play");
                break;
            default: return ::DefWindowProcW(window, message, wide, longer);
        }
        retitle(window);
        return TRUE;
    }
    if (message == WM_TIMER || message == WM_DESTROY) {
        ::PostQuitMessage(0);
        return 0;
    }
    return ::DefWindowProcW(window, message, wide, longer);
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) return 2;
    g_log = argv[1];

    // One second of 440 Hz at about -50 dB, looped.
    constexpr int kRate = 44100;
    static std::vector<short> tone(kRate * 2);
    for (int i = 0; i < kRate; ++i) {
        tone[i * 2] = tone[i * 2 + 1] =
            static_cast<short>(100 * std::sin(6.283185307 * 440 * i / kRate));
    }
    WAVEFORMATEX format{WAVE_FORMAT_PCM, 2, kRate, kRate * 4, 4, 16, 0};
    if (waveOutOpen(&g_out, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
        return 3;
    }
    WAVEHDR header{};
    header.lpData = reinterpret_cast<LPSTR>(tone.data());
    header.dwBufferLength = static_cast<DWORD>(tone.size() * sizeof(short));
    header.dwFlags = WHDR_BEGINLOOP | WHDR_ENDLOOP;
    header.dwLoops = 100000;
    waveOutPrepareHeader(g_out, &header, sizeof(header));
    // dwFlags was reset by preparing in some drivers; set the loop again.
    header.dwFlags |= WHDR_BEGINLOOP | WHDR_ENDLOOP;
    waveOutWrite(g_out, &header, sizeof(header));

    WNDCLASSW type{};
    type.lpfnWndProc = handle;
    type.hInstance = ::GetModuleHandleW(nullptr);
    type.lpszClassName = L"RadioXTestPlayer";
    ::RegisterClassW(&type);
    // Visible (so it counts as a main window) but off screen and never active.
    HWND window = ::CreateWindowExW(WS_EX_NOACTIVATE, type.lpszClassName, L"", WS_POPUP,
                                    -32000, -32000, 100, 100, nullptr, nullptr,
                                    type.hInstance, nullptr);
    if (!window) return 4;
    retitle(window);
    ::ShowWindow(window, SW_SHOWNOACTIVATE);
    ::SetTimer(window, 1, static_cast<UINT>(_wtoi(argv[2])) * 1000, nullptr);
    note("started");

    MSG message;
    while (::GetMessageW(&message, nullptr, 0, 0) > 0) {
        ::TranslateMessage(&message);
        ::DispatchMessageW(&message);
    }
    waveOutReset(g_out);
    waveOutClose(g_out);
    return 0;
}
