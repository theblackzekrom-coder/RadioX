// Prints which controller is connected and which haptics path RadioX would use on
// this PC. No game needed. It opens the DualSense's audio output for a moment only
// if a wired DualSense is present (and writes silence).
//
//   controller_probe.exe [--json]

#include "../src/controller_detect.h"
#include "../src/dualsense_audio.h"
#include "../src/haptics_hook.h"

#include <windows.h>

#include <cstdio>
#include <cstring>

using namespace bridge::haptics;

int main(int argc, char** argv) {
    const bool json = argc > 1 && std::strcmp(argv[1], "--json") == 0;
    const ControllerInfo info = detect_controllers();
    // Windows gamepads as the Windows.Gaming.Input API sees them (read-only: the
    // hook is put straight back).
    const int pads = wgi_scan(true);
    Hook::instance().restore();
    std::string audio = "not applicable";
    std::string endpoint;
    if (info.dualsense && info.dualsense_usb) {
        FloatRing ring;
        DualSenseAudio ds;
        std::string error;
        if (ds.start(&ring, error)) {
            endpoint = ds.endpoint_name();
            audio = "available";
            ds.stop();
        } else {
            audio = "unavailable: " + error;
        }
    } else if (info.dualsense) {
        audio = "Bluetooth: no audio haptics";
    }
    const bool ds_path = audio == "available";
    if (json) {
        std::printf("{\"type\":\"%s\",\"connection\":\"%s\",\"dualsense\":%s,\"usb\":%s,\"xinputSlots\":%d,"
                    "\"wgiGamepads\":%d,\"steam\":%s,\"remapper\":%s,\"audio\":\"%s\",\"path\":\"%s\"}\n",
                    info.type.c_str(), info.connection.c_str(), info.dualsense ? "true" : "false",
                    info.dualsense_usb ? "true" : "false", info.xinput_slots, pads,
                    info.steam_running ? "true" : "false", info.remapper_running ? "true" : "false",
                    audio.c_str(), ds_path ? "dualsense-audio" : "rumble");
        return 0;
    }
    std::printf("Controller:        %s (%s)\n", info.type.c_str(), info.connection.c_str());
    std::printf("DualSense visible: %s%s\n", info.dualsense ? "yes" : "no", info.dualsense_usb ? ", wired" : "");
    std::printf("XInput slots:      %d\n", info.xinput_slots);
    std::printf("Windows gamepads:  %d (Windows.Gaming.Input)\n", pads);
    std::printf("Steam running:     %s\n", info.steam_running ? "yes" : "no");
    std::printf("Remapper running:  %s\n", info.remapper_running ? "yes" : "no");
    std::printf("DualSense audio:   %s%s%s\n", audio.c_str(), endpoint.empty() ? "" : " - ", endpoint.c_str());
    std::printf("Note:              %s\n", info.note.c_str());
    std::printf("Haptics path:      %s\n", ds_path ? "DualSense audio haptics" : "rumble merge (XInput and Windows.Gaming.Input hooks)");
    return 0;
}
