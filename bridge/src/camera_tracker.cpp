#include "camera_tracker.h"

#include <Windows.h>
#include <Xinput.h>

#include <algorithm>
#include <cctype>

namespace bridge::rattle {

const CameraView kCameraViews[6] = {
    {"chase_near", "Chase (near)", false},
    {"chase_far", "Chase (far)", false},
    {"driver", "Driver", true},
    {"cockpit", "Cockpit", true},
    {"hood", "Hood", false},
    {"bumper", "Bumper", false},
};

namespace {

bool same(std::string_view a, std::string_view b) {
    return a.size() == b.size() &&
           std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::tolower(static_cast<unsigned char>(x)) ==
                      std::tolower(static_cast<unsigned char>(y));
           });
}

struct Named {
    std::string_view name;
    int code;
};

}  // namespace

int camera_key_code(std::string_view name) {
    static constexpr Named keys[] = {
        {"None", 0},          {"Tab", VK_TAB},        {"Space", VK_SPACE},
        {"Enter", VK_RETURN}, {"Backspace", VK_BACK}, {"CapsLock", VK_CAPITAL},
        {"Insert", VK_INSERT},{"Delete", VK_DELETE},  {"Home", VK_HOME},
        {"End", VK_END},      {"PageUp", VK_PRIOR},   {"PageDown", VK_NEXT},
        {"Left", VK_LEFT},    {"Right", VK_RIGHT},    {"Up", VK_UP},
        {"Down", VK_DOWN},
    };
    for (const Named& key : keys) {
        if (same(name, key.name)) return key.code;
    }
    if (name.size() == 1) {
        const int c = std::toupper(static_cast<unsigned char>(name[0]));
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return c;
    }
    auto number = [](std::string_view digits) {
        if (digits.empty() || digits.size() > 2) return -1;
        int value = 0;
        for (const char c : digits) {
            if (c < '0' || c > '9') return -1;
            value = value * 10 + (c - '0');
        }
        return value;
    };
    if (name.size() > 1 && (name[0] == 'F' || name[0] == 'f')) {
        const int n = number(name.substr(1));
        if (n >= 1 && n <= 24) return VK_F1 + n - 1;
    }
    if (name.size() == 7 && same(name.substr(0, 6), "Numpad")) {
        const int n = number(name.substr(6));
        if (n >= 0) return VK_NUMPAD0 + n;
    }
    return -1;
}

int camera_button_mask(std::string_view name) {
    static constexpr Named buttons[] = {
        {"None", 0},
        {"A", XINPUT_GAMEPAD_A}, {"B", XINPUT_GAMEPAD_B},
        {"X", XINPUT_GAMEPAD_X}, {"Y", XINPUT_GAMEPAD_Y},
        {"LB", XINPUT_GAMEPAD_LEFT_SHOULDER},
        {"RB", XINPUT_GAMEPAD_RIGHT_SHOULDER},
        {"LS", XINPUT_GAMEPAD_LEFT_THUMB}, {"RS", XINPUT_GAMEPAD_RIGHT_THUMB},
        {"Back", XINPUT_GAMEPAD_BACK}, {"View", XINPUT_GAMEPAD_BACK},
        {"Start", XINPUT_GAMEPAD_START}, {"Menu", XINPUT_GAMEPAD_START},
        {"DPadUp", XINPUT_GAMEPAD_DPAD_UP}, {"DPadDown", XINPUT_GAMEPAD_DPAD_DOWN},
        {"DPadLeft", XINPUT_GAMEPAD_DPAD_LEFT},
        {"DPadRight", XINPUT_GAMEPAD_DPAD_RIGHT},
    };
    for (const Named& button : buttons) {
        if (same(name, button.name)) return button.code;
    }
    return -1;
}

bool parse_camera_order(std::string_view order, std::vector<int>& views) {
    std::vector<int> out;
    while (!order.empty()) {
        const size_t comma = order.find(',');
        std::string_view item = order.substr(0, comma);
        order = comma == std::string_view::npos ? std::string_view{}
                                                : order.substr(comma + 1);
        while (!item.empty() && item.front() == ' ') item.remove_prefix(1);
        while (!item.empty() && item.back() == ' ') item.remove_suffix(1);
        int found = -1;
        for (int i = 0; i < static_cast<int>(std::size(kCameraViews)); ++i) {
            if (item == kCameraViews[i].id) found = i;
        }
        if (found < 0 || std::find(out.begin(), out.end(), found) != out.end()) {
            return false;
        }
        out.push_back(found);
    }
    if (out.empty()) return false;
    views = std::move(out);
    return true;
}

CameraCycle::CameraCycle() {
    configure(kDefaultCameraOrder, kDefaultCameraView);
}

void CameraCycle::configure(std::string_view order, std::string_view default_view) {
    std::vector<int> views;
    if (!parse_camera_order(order, views)) {
        parse_camera_order(kDefaultCameraOrder, views);
    }
    auto position_of = [&views](std::string_view id) {
        for (size_t i = 0; i < views.size(); ++i) {
            if (id == kCameraViews[views[i]].id) return static_cast<int>(i);
        }
        return -1;
    };
    int start = position_of(default_view);
    if (start < 0) start = position_of(kDefaultCameraView);
    if (start < 0) start = 0;
    if (views == views_ && static_cast<size_t>(start) == default_position_) return;
    views_ = std::move(views);
    default_position_ = position_ = static_cast<size_t>(start);
}

InputEvents PressDetector::step(const InputSample& sample) {
    InputEvents events;
    if (!sample.focused) {
        primed_ = false;
        return events;
    }
    if (primed_) {
        const bool key = sample.camera_key && !previous_.camera_key &&
                         !sample.modifier;
        const bool button = sample.camera_button && !previous_.camera_button;
        events.camera = key || button;
        events.resync = sample.resync_key && !previous_.resync_key &&
                        !sample.modifier;
    }
    previous_ = sample;
    primed_ = true;
    return events;
}

InputReader::InputReader() {
    for (const wchar_t* name : {L"xinput1_4.dll", L"xinput9_1_0.dll"}) {
        HMODULE module = ::LoadLibraryExW(name, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!module) continue;
        get_state_ = reinterpret_cast<void*>(::GetProcAddress(module, "XInputGetState"));
        if (get_state_) {
            xinput_module_ = module;
            break;
        }
        ::FreeLibrary(module);
    }
}

InputReader::~InputReader() {
    if (xinput_module_) ::FreeLibrary(static_cast<HMODULE>(xinput_module_));
}

InputSample InputReader::read(const CameraOptions& options) {
    InputSample sample;
    DWORD process = 0;
    const HWND window = ::GetForegroundWindow();
    if (window) ::GetWindowThreadProcessId(window, &process);
    if (process != ::GetCurrentProcessId()) return sample;
    sample.focused = true;

    auto down = [](int code) {
        return code > 0 && (::GetAsyncKeyState(code) & 0x8000) != 0;
    };
    sample.camera_key = down(camera_key_code(options.key));
    sample.resync_key = down(camera_key_code(options.resync_key));
    sample.modifier = down(VK_MENU) || down(VK_SHIFT) || down(VK_LWIN) || down(VK_RWIN);

    const int mask = camera_button_mask(options.button);
    if (mask > 0 && get_state_) {
        using GetState = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
        const uint64_t now = ::GetTickCount64();
        for (DWORD pad = 0; pad < 4; ++pad) {
            // Asking an empty slot is slow, so only do it now and then.
            if (now < retry_ms_[pad]) continue;
            XINPUT_STATE state{};
            if (reinterpret_cast<GetState>(get_state_)(pad, &state) != ERROR_SUCCESS) {
                retry_ms_[pad] = now + 2000;
                continue;
            }
            if (state.Gamepad.wButtons & mask) sample.camera_button = true;
        }
    }
    return sample;
}

}  // namespace bridge::rattle
