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

bool parse_hotkey(std::string_view text, Hotkey& out) {
    Hotkey hotkey;
    for (size_t plus = text.find('+'); plus != std::string_view::npos;
         plus = text.find('+')) {
        const std::string_view part = text.substr(0, plus);
        if (same(part, "Ctrl") && !hotkey.ctrl) {
            hotkey.ctrl = true;
        } else if (same(part, "Shift") && !hotkey.shift) {
            hotkey.shift = true;
        } else if (same(part, "Alt") && !hotkey.alt) {
            hotkey.alt = true;
        } else {
            return false;
        }
        text.remove_prefix(plus + 1);
    }
    hotkey.key = camera_key_code(text);
    const bool modified = hotkey.ctrl || hotkey.shift || hotkey.alt;
    if (hotkey.key < 0 || (hotkey.key == 0 && modified)) return false;
    out = hotkey;
    return true;
}

bool validate_skip_options(const SkipOptions& skip, const CameraOptions& camera,
                           std::string* error) {
    auto fail = [error](const char* why) {
        if (error) *error = why;
        return false;
    };
    if (skip.pad_mode != "single" && skip.pad_mode != "chord" &&
        skip.pad_mode != "off") {
        return fail("controller mode must be single, chord or off");
    }
    const int button = camera_button_mask(skip.pad_button);
    const int modifier = camera_button_mask(skip.pad_modifier);
    const int next = camera_button_mask(skip.pad_next);
    const int previous = camera_button_mask(skip.pad_previous);
    if (button < 0 || modifier < 0 || next < 0 || previous < 0) {
        return fail("unknown controller button");
    }
    if (skip.pad_mode == "single" && button &&
        button == camera_button_mask(camera.button)) {
        return fail("that button changes the camera");
    }
    if (skip.pad_mode == "chord" && modifier) {
        if (next == modifier || previous == modifier) {
            return fail("the modifier cannot also be next or previous");
        }
        if (next && next == previous) {
            return fail("next and previous need different buttons");
        }
        const int camera_button = camera_button_mask(camera.button);
        if (camera_button > 0 && (camera_button == modifier ||
                                  camera_button == next || camera_button == previous)) {
            return fail("that button changes the camera");
        }
    }
    Hotkey a, b;
    if (!parse_hotkey(skip.key_next, a) || !parse_hotkey(skip.key_previous, b)) {
        return fail("unknown hotkey; use for example Ctrl+N, F7 or None");
    }
    if (a.key && a.key == b.key && a.ctrl == b.ctrl && a.alt == b.alt) {
        return fail("next and previous need different hotkeys");
    }
    Hotkey panic;
    if (!parse_hotkey(skip.panic_key, panic) || !panic.key ||
        (!panic.ctrl && !panic.alt &&
         (panic.key < VK_F1 || panic.key > VK_F24))) {
        return fail("the safe mode hotkey needs Ctrl or Alt, or an F key");
    }
    for (const Hotkey& hotkey : {a, b}) {
        if (hotkey.key == panic.key && hotkey.ctrl == panic.ctrl &&
            hotkey.alt == panic.alt) {
            return fail("that combination is the safe mode hotkey");
        }
    }
    for (const Hotkey& hotkey : {a, b, panic}) {
        if (hotkey.key && !hotkey.ctrl && !hotkey.alt &&
            (hotkey.key == camera_key_code(camera.key) ||
             hotkey.key == camera_key_code(camera.resync_key))) {
            return fail("that key is used for the camera");
        }
    }
    if (skip.sound_volume > 100) return fail("volume must be 0-100");
    return true;
}

void sample_keyboard(InputSample& sample, const CameraOptions& camera,
                     const SkipOptions& skip, const std::function<bool(int)>& down) {
    auto held = [&down](int code) { return code > 0 && down(code); };
    sample.camera_key = held(camera_key_code(camera.key));
    sample.resync_key = held(camera_key_code(camera.resync_key));
    sample.ctrl = held(VK_CONTROL);
    sample.shift = held(VK_SHIFT);
    sample.alt = held(VK_MENU);
    sample.windows = held(VK_LWIN) || held(VK_RWIN);
    sample.modifier = sample.alt || sample.shift || sample.windows;
    Hotkey hotkey;
    sample.next_key = parse_hotkey(skip.key_next, hotkey) && held(hotkey.key);
    sample.previous_key = parse_hotkey(skip.key_previous, hotkey) && held(hotkey.key);
    sample.panic_key = parse_hotkey(skip.panic_key, hotkey) && held(hotkey.key);
    if (skip.media_keys) {
        sample.media_next = held(VK_MEDIA_NEXT_TRACK);
        sample.media_previous = held(VK_MEDIA_PREV_TRACK);
    }
}

InputEvents PressDetector::step(const InputSample& sample, const SkipOptions& skip) {
    InputEvents events;
    if (!sample.focused) {
        primed_ = false;
        for (int& armed : armed_) armed = 0;
        return events;
    }
    if (primed_) {
        const bool key = sample.camera_key && !previous_.camera_key &&
                         !sample.modifier;
        const bool button = sample.camera_button && !previous_.camera_button;
        events.camera = key || button;
        events.resync = sample.resync_key && !previous_.resync_key &&
                        !sample.modifier;

        // Ctrl and Alt must match exactly. Extra Shift is allowed: it is the
        // clutch in FH5.
        auto pressed = [&sample](const std::string& binding, bool now, bool before) {
            Hotkey hotkey;
            return now && !before && parse_hotkey(binding, hotkey) && hotkey.key &&
                   sample.ctrl == hotkey.ctrl && sample.alt == hotkey.alt &&
                   (!hotkey.shift || sample.shift) && !sample.windows;
        };
        events.next = pressed(skip.key_next, sample.next_key, previous_.next_key);
        events.previous =
            pressed(skip.key_previous, sample.previous_key, previous_.previous_key);

        const int single =
            skip.pad_mode == "single" ? camera_button_mask(skip.pad_button) : 0;
        for (int pad = 0; pad < 4; ++pad) {
            if (single <= 0 || !sample.pad_connected[pad] ||
                (armed_[pad] && armed_[pad] != single)) {
                armed_[pad] = 0;
                continue;
            }
            const bool down = (sample.pads[pad] & single) != 0;
            const bool was = (previous_.pads[pad] & single) != 0;
            if (down && !was && previous_.pad_connected[pad]) {
                armed_[pad] = single;
                held_since_[pad] = sample.time_ms;
            } else if (!down && armed_[pad]) {
                armed_[pad] = 0;
                if (sample.time_ms - held_since_[pad] >= kHoldPreviousMs) {
                    events.previous = true;
                } else {
                    events.next = true;
                }
            }
        }

        const int modifier =
            skip.pad_mode == "chord" ? camera_button_mask(skip.pad_modifier) : 0;
        const int next = camera_button_mask(skip.pad_next);
        const int previous = camera_button_mask(skip.pad_previous);
        for (int pad = 0; modifier > 0 && pad < 4; ++pad) {
            const int now = sample.pads[pad];
            const int before = previous_.pads[pad];
            if (!(now & modifier) || !(before & modifier)) continue;
            auto tapped = [&](int mask) {
                return mask > 0 && mask != modifier && (now & mask) && !(before & mask);
            };
            const bool forward = tapped(next);
            const bool back = tapped(previous);
            if (forward != back) {  // both at once is ambiguous
                events.next |= forward;
                events.previous |= back;
            }
        }
        events.media_next = sample.media_next && !previous_.media_next;
        events.media_previous = sample.media_previous && !previous_.media_previous;
        if (pressed(skip.panic_key, sample.panic_key, previous_.panic_key)) {
            events = {};
            events.panic = true;
        }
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

InputSample InputReader::read(const CameraOptions& camera, const SkipOptions& skip) {
    InputSample sample;
    DWORD process = 0;
    const HWND window = ::GetForegroundWindow();
    if (window) ::GetWindowThreadProcessId(window, &process);
    if (process != ::GetCurrentProcessId()) return sample;
    sample.focused = true;

    sample_keyboard(sample, camera, skip, [](int code) {
        return (::GetAsyncKeyState(code) & 0x8000) != 0;
    });

    const int camera_mask = camera_button_mask(camera.button);
    const bool pads = skip.pad_mode != "off";
    sample.time_ms = ::GetTickCount64();
    if ((camera_mask > 0 || pads) && get_state_) {
        using GetState = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
        const uint64_t now = sample.time_ms;
        for (DWORD pad = 0; pad < 4; ++pad) {
            // Asking an empty slot is slow, so only do it now and then.
            if (now < retry_ms_[pad]) continue;
            XINPUT_STATE state{};
            if (reinterpret_cast<GetState>(get_state_)(pad, &state) != ERROR_SUCCESS) {
                retry_ms_[pad] = now + 2000;
                continue;
            }
            sample.pad_connected[pad] = true;
            sample.pads[pad] = state.Gamepad.wButtons;
            if (camera_mask > 0 && (state.Gamepad.wButtons & camera_mask)) {
                sample.camera_button = true;
            }
        }
    }
    return sample;
}

}  // namespace bridge::rattle
