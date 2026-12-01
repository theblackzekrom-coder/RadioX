#include "audio_apps.h"

#include <Windows.h>
#include <TlHelp32.h>
#include <audiopolicy.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <cwctype>
#include <map>
#include <unordered_set>

namespace bridge {

namespace {

using Microsoft::WRL::ComPtr;

std::string narrow(const std::wstring& value) {
    if (value.empty()) return {};
    const int size = ::WideCharToMultiByte(CP_UTF8, 0, value.data(),
                                           static_cast<int>(value.size()), nullptr, 0,
                                           nullptr, nullptr);
    if (size <= 0) return {};
    std::string out(static_cast<size_t>(size), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()),
                          out.data(), size, nullptr, nullptr);
    return out;
}

std::wstring lower(std::wstring value) {
    for (wchar_t& c : value) c = static_cast<wchar_t>(std::towlower(c));
    return value;
}

// Every running process: id -> exe file name.
std::map<DWORD, std::wstring> processes() {
    std::map<DWORD, std::wstring> out;
    const HANDLE snapshot = ::CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return out;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    if (::Process32FirstW(snapshot, &entry)) {
        do {
            out[entry.th32ProcessID] = entry.szExeFile;
        } while (::Process32NextW(snapshot, &entry));
    }
    ::CloseHandle(snapshot);
    return out;
}

}  // namespace

void* find_app_window(const std::wstring& exe, std::string* title) {
    struct Search {
        std::unordered_set<DWORD> ids;
        HWND window = nullptr;
        std::wstring title;
    } search;
    const std::wstring wanted = lower(exe);
    for (const auto& [id, name] : processes()) {
        if (lower(name) == wanted) search.ids.insert(id);
    }
    if (search.ids.empty()) return nullptr;
    ::EnumWindows(
        [](HWND window, LPARAM parameter) -> BOOL {
            auto& state = *reinterpret_cast<Search*>(parameter);
            DWORD id = 0;
            ::GetWindowThreadProcessId(window, &id);
            if (!state.ids.count(id) || !::IsWindowVisible(window) ||
                ::GetWindow(window, GW_OWNER) ||
                (::GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW)) {
                return TRUE;
            }
            // Asks for the stored caption, so a hung program cannot stall us.
            wchar_t text[256] = {};
            const int length = ::InternalGetWindowText(window, text, 256);
            if (length <= 0) return TRUE;
            state.window = window;
            state.title.assign(text, static_cast<size_t>(length));
            return FALSE;
        },
        reinterpret_cast<LPARAM>(&search));
    if (title) *title = narrow(search.title);
    return search.window;
}

bool send_app_command(void* window, AppCommand command) {
    if (!window) return false;
    int code = APPCOMMAND_MEDIA_NEXTTRACK;
    switch (command) {
        case AppCommand::Play: code = APPCOMMAND_MEDIA_PLAY; break;
        case AppCommand::Pause: code = APPCOMMAND_MEDIA_PAUSE; break;
        case AppCommand::Next: code = APPCOMMAND_MEDIA_NEXTTRACK; break;
        case AppCommand::Previous: code = APPCOMMAND_MEDIA_PREVIOUSTRACK; break;
    }
    const HWND target = static_cast<HWND>(window);
    DWORD_PTR result = 0;
    return ::SendMessageTimeoutW(target, WM_APPCOMMAND, reinterpret_cast<WPARAM>(target),
                                 MAKELPARAM(0, code), SMTO_ABORTIFHUNG | SMTO_BLOCK, 500,
                                 &result) != 0;
}

std::vector<AudioApp> list_audio_apps() {
    const HRESULT com = ::CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    std::map<std::wstring, bool> found;  // exe -> playing
    {
        const auto running = processes();
        ComPtr<IMMDeviceEnumerator> devices;
        ComPtr<IMMDeviceCollection> outputs;
        UINT count = 0;
        if (SUCCEEDED(::CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                         IID_PPV_ARGS(&devices))) &&
            SUCCEEDED(devices->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &outputs))) {
            outputs->GetCount(&count);
        }
        for (UINT d = 0; d < count; ++d) {
            ComPtr<IMMDevice> device;
            ComPtr<IAudioSessionManager2> manager;
            ComPtr<IAudioSessionEnumerator> sessions;
            int total = 0;
            if (FAILED(outputs->Item(d, &device)) ||
                FAILED(device->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr,
                                        reinterpret_cast<void**>(manager.GetAddressOf()))) ||
                FAILED(manager->GetSessionEnumerator(&sessions)) ||
                FAILED(sessions->GetCount(&total))) {
                continue;
            }
            for (int i = 0; i < total; ++i) {
                ComPtr<IAudioSessionControl> control;
                ComPtr<IAudioSessionControl2> details;
                DWORD id = 0;
                AudioSessionState state = AudioSessionStateInactive;
                if (FAILED(sessions->GetSession(i, &control)) ||
                    FAILED(control.As(&details)) ||
                    details->IsSystemSoundsSession() == S_OK ||
                    FAILED(details->GetProcessId(&id)) || id == 0 ||
                    id == ::GetCurrentProcessId() ||
                    FAILED(control->GetState(&state)) || state == AudioSessionStateExpired) {
                    continue;
                }
                const auto process = running.find(id);
                if (process == running.end()) continue;
                const std::wstring name = lower(process->second);
                if (name.rfind(L"forzahorizon", 0) == 0) continue;
                found[process->second] |= state == AudioSessionStateActive;
            }
        }
    }
    if (SUCCEEDED(com)) ::CoUninitialize();

    std::vector<AudioApp> apps;
    for (const auto& [exe, playing] : found) {
        AudioApp app;
        app.exe = narrow(exe);
        app.playing = playing;
        find_app_window(exe, &app.title);
        apps.push_back(std::move(app));
    }
    std::stable_sort(apps.begin(), apps.end(), [](const AudioApp& a, const AudioApp& b) {
        return a.playing > b.playing;
    });
    return apps;
}

}  // namespace bridge
