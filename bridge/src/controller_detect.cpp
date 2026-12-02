#include "controller_detect.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <setupapi.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cwctype>
#include <vector>

namespace bridge::haptics {

namespace {

// {4D1E55B2-F16F-11CF-88CB-001111000030}
const GUID kHidGuid = {0x4D1E55B2, 0xF16F, 0x11CF, {0x88, 0xCB, 0x00, 0x11, 0x11, 0x00, 0x00, 0x30}};

std::wstring lower(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return s;
}

bool process_running(const wchar_t* const* names, size_t count) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W e{sizeof(e)};
    bool found = false;
    for (BOOL ok = Process32FirstW(snap, &e); ok && !found; ok = Process32NextW(snap, &e)) {
        for (size_t i = 0; i < count; ++i) {
            if (_wcsicmp(e.szExeFile, names[i]) == 0) found = true;
        }
    }
    CloseHandle(snap);
    return found;
}

struct XInputState { DWORD packet; WORD buttons; BYTE lt, rt; SHORT lx, ly, rx, ry; };
using GetStateFn = DWORD(WINAPI*)(DWORD, XInputState*);

int xinput_connected() {
    HMODULE m = LoadLibraryW(L"xinput1_4.dll");   // reference counted; harmless
    if (!m) return 0;
    auto get = reinterpret_cast<GetStateFn>(GetProcAddress(m, "XInputGetState"));
    int n = 0;
    if (get) {
        for (DWORD i = 0; i < 4; ++i) {
            XInputState s{};
            if (get(i, &s) == ERROR_SUCCESS) ++n;
        }
    }
    FreeLibrary(m);
    return n;
}

}  // namespace

int classify_hid_path(const std::wstring& path, bool& usb) {
    const std::wstring p = lower(path);
    usb = false;
    // USB:       \\?\hid#vid_054c&pid_0ce6#...
    // Bluetooth: \\?\hid#{00001124-0000-1000-8000-00805f9b34fb}_vid&0002054c_pid&0ce6#...
    const bool bt = p.find(L"{00001124-0000-1000-8000-00805f9b34fb}") != std::wstring::npos;
    const bool sony = p.find(L"vid_054c") != std::wstring::npos || p.find(L"vid&0002054c") != std::wstring::npos;
    if (!sony) return 0;
    int kind = 0;
    if (p.find(L"pid_0ce6") != std::wstring::npos || p.find(L"pid&0ce6") != std::wstring::npos) kind = 1;
    if (p.find(L"pid_0df2") != std::wstring::npos || p.find(L"pid&0df2") != std::wstring::npos) kind = 2;
    if (kind) usb = !bt;
    return kind;
}

ControllerInfo detect_controllers() {
    ControllerInfo info;
    int best = 0;
    bool best_usb = false;
    HDEVINFO set = SetupDiGetClassDevsW(&kHidGuid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set != INVALID_HANDLE_VALUE) {
        SP_DEVICE_INTERFACE_DATA data{sizeof(data)};
        for (DWORD i = 0; SetupDiEnumDeviceInterfaces(set, nullptr, &kHidGuid, i, &data); ++i) {
            DWORD size = 0;
            SetupDiGetDeviceInterfaceDetailW(set, &data, nullptr, 0, &size, nullptr);
            if (size < sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W) || size > 4096) continue;
            std::vector<unsigned char> buffer(size);
            auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buffer.data());
            detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
            if (!SetupDiGetDeviceInterfaceDetailW(set, &data, detail, size, nullptr, nullptr)) continue;
            bool usb = false;
            const int kind = classify_hid_path(detail->DevicePath, usb);
            if (kind && (!best || (usb && !best_usb))) {
                best = kind;
                best_usb = usb;
            }
        }
        SetupDiDestroyDeviceInfoList(set);
    }
    info.xinput_slots = xinput_connected();
    static const wchar_t* const steam[] = {L"steam.exe", L"steamwebhelper.exe"};
    static const wchar_t* const remap[] = {L"DS4Windows.exe", L"DualSenseX.exe", L"DSX.exe", L"reWASD.exe", L"JoyShockMapper.exe"};
    info.steam_running = process_running(steam, 1);
    info.remapper_running = process_running(remap, 5);
    if (best) {
        info.dualsense = true;
        info.dualsense_usb = best_usb;
        info.type = best == 2 ? "DualSense Edge" : "DualSense";
        info.connection = best_usb ? "USB" : "Bluetooth";
        if (info.xinput_slots > 0) {
            info.note = "The game also sees an XInput controller: Steam Input or a remapper is translating the DualSense.";
        }
    } else if (info.xinput_slots > 0) {
        info.type = (info.steam_running || info.remapper_running) ? "Xbox / XInput controller (or an emulated one)"
                                                                   : "Xbox / XInput controller";
        info.connection = "unknown";
        info.note = "No DualSense is visible on the HID bus (it may be hidden by Steam Input, HidHide or a remapper).";
    } else {
        info.note = "No controller found.";
    }
    return info;
}

}  // namespace bridge::haptics
