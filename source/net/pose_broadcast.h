#pragma once

#include "net/client.h"

namespace tt::net {

// Place._placeTeleportInPostZoneComplete broadcasts even if the Toon
// never touches the controls. Keep the last landing until it is sent.
class PoseBroadcast {
public:
    void refresh() { pending_ = true; }

    void update(Client& client, uint32_t now, bool moving, bool boat, float x, float y, float z, float h) {
        if (boat != boat_) {
            if (!client.sendSetParent(boat ? kParentDonaldsBoat : kParentRender)) return;
            boat_ = boat;
            refresh();
        }
        constexpr uint32_t kIntervalMs = 200; // 5 Hz
        const bool due = pending_ || (moving ? now - last_ >= kIntervalMs : moving_);
        moving_ = moving;
        if (!due) return;
        pending_ = !client.sendPosHpr(x, y, z, h, 0, 0) || (!moving && !client.sendStop());
        if (!pending_ && moving) last_ = now;
    }

private:
    uint32_t last_ = 0;
    bool moving_ = false;
    bool pending_ = true;
    bool boat_ = false;
};

} // namespace tt::net
