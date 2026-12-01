// One poll of the game's controls: camera tracking, skip commands and the safe
// mode hotkey. In safe mode nothing at all is read.

#pragma once

#include "camera_tracker.h"

#include <functional>

namespace bridge {

class SafeMode;
class Transport;
namespace rattle { class Controller; }

struct InputPumpDeps {
    // Reads the devices; InputReader::read outside tests.
    std::function<rattle::InputSample(const rattle::CameraOptions&,
                                      const rattle::SkipOptions&)> read;
    // The current bindings. Asked for about four times a second.
    std::function<void(rattle::CameraOptions&, rattle::SkipOptions&)> bindings;
    rattle::Controller* rattle = nullptr;
    Transport* transport = nullptr;
    SafeMode* safety = nullptr;
};

class InputPump {
public:
    static constexpr int kRefreshTicks = 25;

    explicit InputPump(InputPumpDeps deps) : deps_(std::move(deps)) {}
    void tick();  // every 10 ms

private:
    InputPumpDeps deps_;
    rattle::PressDetector presses_;
    rattle::CameraOptions camera_;
    rattle::SkipOptions skip_;
    int ticks_ = 0;
};

}  // namespace bridge
