// Follows the game's camera by watching the camera-cycle key and controller
// button. The game does not report its camera, so this counts presses through
// the same list of views. Input is only ever read, never injected or blocked.

#pragma once

#include <cstdint>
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

// One poll of the input devices.
struct InputSample {
    bool focused = false;
    bool camera_key = false;
    bool resync_key = false;
    bool modifier = false;       // Alt, Shift or Windows (Alt+Tab, overlays)
    bool camera_button = false;  // on any controller
};

struct InputEvents {
    bool camera = false;
    bool resync = false;
};

// Turns samples into presses. Nothing counts while the window is unfocused,
// and a control already held when focus returns is not a new press.
class PressDetector {
public:
    InputEvents step(const InputSample& sample);

private:
    InputSample previous_;
    bool primed_ = false;
};

// Reads the real devices. Returns an unfocused, empty sample (without touching
// any input) unless the foreground window belongs to this process.
class InputReader {
public:
    InputReader();
    ~InputReader();
    InputReader(const InputReader&) = delete;
    InputReader& operator=(const InputReader&) = delete;

    InputSample read(const CameraOptions& options);

private:
    void* xinput_module_ = nullptr;
    void* get_state_ = nullptr;
    uint64_t retry_ms_[4] = {};  // when to look at an empty controller slot again
};

}  // namespace bridge::rattle
