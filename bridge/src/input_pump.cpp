#include "input_pump.h"

#include "rattle_controller.h"
#include "safety.h"
#include "transport.h"

namespace bridge {

void InputPump::tick() {
    if (ticks_++ % kRefreshTicks == 0) {
        deps_.bindings(camera_, skip_);
        if (deps_.rattle) deps_.rattle->set_camera_options(camera_);
    }
    if (deps_.safety && deps_.safety->active()) {
        // A control held now must not count as a press afterwards.
        presses_ = {};
        return;
    }
    const rattle::InputEvents events = presses_.step(deps_.read(camera_, skip_), skip_);
    if (events.panic) {
        if (deps_.safety) deps_.safety->enter("hotkey");
        return;
    }
    if (deps_.rattle && deps_.rattle->enabled()) {
        if (events.resync) {
            deps_.rattle->camera_resync();
        } else if (events.camera) {
            deps_.rattle->camera_press();
        }
    }
    if (!deps_.transport) return;
    // Skipping also works in menus and while paused.
    if (events.next) deps_.transport->post(TransportAction::Next);
    if (events.previous) deps_.transport->post(TransportAction::Previous);
    if (events.media_next) deps_.transport->post(TransportAction::Next, true);
    if (events.media_previous) deps_.transport->post(TransportAction::Previous, true);
}

}  // namespace bridge
