#pragma once

#include "net/client.h"

namespace tt::world {

// The scene may finish loading while Wi-Fi is reconnecting. Keep just the
// latest successful static load until the same Toon can open its interest.
class PlaceHandoff {
public:
    void cancel() { pending_ = 0; relocating_ = false; }

    // The network can finish rejoining before the replacement scene
    // has installed its spawn. Never publish the previous floor's pose.
    void relocate() { pending_ = 0; relocating_ = true; }
    bool relocating() const { return relocating_; }

    void loaded(net::Client& client, uint32_t destination) {
        const bool alreadyThere = relocating_ && client.inZone() && client.zoneId() == destination;
        cancel();
        if (alreadyThere) return;
        if (!client.changeZone(destination) && destination < net::Client::kDynamicZonesBegin &&
            !TutorialZones::isTutorialPlace(destination))
            pending_ = destination;
    }

    void resume(net::Client& client, uint32_t scene) {
        if (!pending_) return;
        if (client.inTutorial() || client.avatarListReady() || client.fatal() || scene != pending_) {
            cancel();
        } else if (client.inZone() && (client.zoneId() == pending_ || client.changeZone(pending_))) {
            cancel();
        }
    }

private:
    uint32_t pending_ = 0;
    bool relocating_ = false;
};

} // namespace tt::world
