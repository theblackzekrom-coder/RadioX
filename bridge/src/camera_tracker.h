// Game-window input for camera tracking and skip controls.
//
// The game does not report its camera, so this counts presses of the camera
// controls through the same list of views. Skip commands come from a controller
// chord, keyboard hotkeys and the media keys. Input is only ever read, never
// injected or blocked, so the game still sees every press.

#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace bridge::rattle {

struct CameraView {
    const char* id;
    const char* name;
    bool interior;
};

// Every view an order may name.
extern const CameraView kCameraViews[6];

inline constexpr const char* kDefaultCameraOrder =
    "chase_near,chase_far,driver,cockpit,hood,bumper";
inline constexpr const char* kDefaultCameraView = "chase_far";

// Stored in options.json.
struct CameraOptions {
    std::string key = "Tab";          // keyboard camera key, or "None"
    std::string button = "RB";        // controller camera button, or "None"
    std::string resync_key = "F9";    // resets to default_view, or "None"
    std::string order = kDefaultCameraOrder;
    std::string default_view = kDefaultCameraView;
};

// Virtual-key code for a key name; 0 for "None", -1 if unknown.
int camera_key_code(std::string_view name);
// XInput button mask for a button name; 0 for "None", -1 if unknown.
int camera_button_mask(std::string_view name);
// Comma-separated view ids, each at most once.
bool parse_camera_order(std::string_view order, std::vector<int>& views);

class CameraCycle {
public:
    CameraCycle();
    // Falls back to the built-in order and default when the values are invalid.
    // The tracked view is reset only when the list actually changes.
    void configure(std::string_view order, std::string_view default_view);
    void next() { position_ = (position_ + 1) % views_.size(); }
    void reset() { position_ = default_position_; }
    const CameraView& current() const { return kCameraViews[views_[position_]]; }

private:
    std::vector<int> views_;
    size_t position_ = 0;
    size_t default_position_ = 0;
};

// Skip bindings, stored in options.json and editable on the dashboard.
//
// "single": tap pad_button for next, hold it for previous, decided on release.
// "chord": hold pad_modifier and tap pad_next or pad_previous.
// The default button avoids D-pad Right, which changes FH5's radio station; the
// chord modifier is a right-hand control, so it can be held while steering; the
// keyboard defaults avoid the arrows, which move FH5's camera.
struct SkipOptions {
    std::string pad_mode = "single";  // "single", "chord" or "off"
    std::string pad_button = "DPadLeft";
    std::string pad_modifier = "RS";  // held in chord mode; "None" disables it
    std::string pad_next = "DPadDown";
    std::string pad_previous = "DPadLeft";
    std::string key_next = "Ctrl+N";  // or "None"
    std::string key_previous = "Ctrl+B";
    bool media_keys = true;
    bool sound = true;                // confirmation sound
    uint32_t sound_volume = 40;       // percent
    // Enters safe mode: rattle, screen shake and input reading off.
    std::string panic_key = "Ctrl+Shift+F12";
};

// Holding the single button at least this long means previous.
inline constexpr uint64_t kHoldPreviousMs = 500;

struct Hotkey {
    int key = 0;  // virtual-key code; 0 = disabled
    bool ctrl = false;
    bool shift = false;
    bool alt = false;
};

// "None", a key name, or modifiers and a key such as "Ctrl+Shift+F5".
bool parse_hotkey(std::string_view text, Hotkey& out);
// Checks that the bindings parse and cannot trigger each other or the camera.
bool validate_skip_options(const SkipOptions& skip, const CameraOptions& camera,
                           std::string* error = nullptr);

// One poll of the input devices.
struct InputSample {
    bool focused = false;
    bool camera_key = false;
    bool resync_key = false;
    bool modifier = false;       // Alt, Shift or Windows (Alt+Tab, overlays)
    bool camera_button = false;  // on any controller
    uint16_t pads[4] = {};       // XInput button bits of each controller
    bool next_key = false;       // the main key of each hotkey
    bool previous_key = false;
    bool ctrl = false;
    bool shift = false;
    bool alt = false;
    bool windows = false;
    bool media_next = false;
    bool media_previous = false;
    bool panic_key = false;      // the main key of the panic hotkey
    bool pad_connected[4] = {};
    uint64_t time_ms = 0;        // when the sample was taken
};

struct InputEvents {
    bool camera = false;
    bool resync = false;
    bool panic = false;           // nothing else is reported with it
    bool next = false;            // controller or hotkey
    bool previous = false;
    bool media_next = false;
    bool media_previous = false;
};

// Fills the keyboard part of a sample. `down` reports whether a virtual key is
// held.
void sample_keyboard(InputSample& sample, const CameraOptions& camera,
                     const SkipOptions& skip, const std::function<bool(int)>& down);

// Turns samples into presses. Nothing counts while the window is unfocused,
// and a control already held when focus returns is not a new press.
//
// The controller chord needs the modifier held before the direction goes down,
// on the same controller, so no single press can trigger it. The single button
// counts when it is released; a press interrupted by lost focus, a disconnect
// or a new binding counts for nothing.
class PressDetector {
public:
    InputEvents step(const InputSample& sample, const SkipOptions& skip = {});

private:
    InputSample previous_;
    bool primed_ = false;
    int armed_[4] = {};           // button mask being held on each controller
    uint64_t held_since_[4] = {};
};

// Reads the real devices. Returns an unfocused, empty sample (without touching
// any input) unless the foreground window belongs to this process.
class InputReader {
public:
    InputReader();
    ~InputReader();
    InputReader(const InputReader&) = delete;
    InputReader& operator=(const InputReader&) = delete;

    InputSample read(const CameraOptions& camera, const SkipOptions& skip);

private:
    void* xinput_module_ = nullptr;
    void* get_state_ = nullptr;
    uint64_t retry_ms_[4] = {};  // when to look at an empty controller slot again
};

}  // namespace bridge::rattle
