// Which controller is connected, and how: the answer decides the haptics path.

#pragma once

#include <string>

namespace bridge::haptics {

struct ControllerInfo {
    // "DualSense", "DualSense Edge", "Xbox / XInput controller", "Emulated gamepad" or "none".
    std::string type = "none";
    // "USB", "Bluetooth", "virtual" or "unknown".
    std::string connection = "unknown";
    bool dualsense = false;       // a DualSense or Edge is visible on the HID bus
    bool dualsense_usb = false;   // ... and it is wired
    int xinput_slots = 0;         // controllers XInput reports as connected
    bool steam_running = false;   // Steam (and so possibly Steam Input) is running
    bool remapper_running = false; // DS4Windows, DualSenseX or similar
    std::string note;             // one line for the diagnostic
    std::string ids;              // "vid:pid" of the game controllers seen on the HID bus (test recorder)
};

// Reads the HID bus, XInput and the process list. Not for the audio thread.
ControllerInfo detect_controllers();

// Classifies a HID device path; exposed for the tests. Returns 0 for a non Sony
// device, 1 for a DualSense, 2 for a DualSense Edge. `usb` says wired.
// "vid:pid" of a known game-controller maker's HID path, else "" (test recorder).
std::string game_controller_ids(const std::wstring& path);

int classify_hid_path(const std::wstring& path, bool& usb);

}  // namespace bridge::haptics
