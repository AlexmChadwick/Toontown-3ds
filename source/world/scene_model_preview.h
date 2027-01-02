#pragma once

#include "core/memory.h"
#include "world/asset_loader.h"

namespace tt::world {

// Main thread only. The existing asset worker owns the model until the
// departure has completed and the previous scene's GPU queue is empty.
class SceneModelPreview {
public:
    bool begin(u32 zone, const char* path, size_t bytes) {
        cancel();
        // Keep the street cover reserve even with the largest eligible
        // model. Larger or separately pooled assets use the normal path.
        constexpr size_t limit = 1024u * 1024u;
        if (!zone || !bytes || bytes > limit || !AssetLoader::available() ||
            mem::linearFreeBytes() < 8u * 1024u * 1024u + limit) return false;
        ticket_ = AssetLoader::requestModel(path);
        zone_ = zone;
        return ticket_ != kNoTicket;
    }

    bool ready(u32 zone) const {
        return ticket_ && zone == zone_ && AssetLoader::poll(ticket_) == LoadStatus::Ready;
    }

    // dst must be empty. Never block the card on a queued or stale job.
    bool take(u32 zone, render::Model& dst) {
        if (ticket_ && zone == zone_ && AssetLoader::takeModel(ticket_, dst)) {
            ticket_ = kNoTicket;
            return true;
        }
        cancel();
        return false;
    }

    void cancel() {
        if (ticket_) AssetLoader::cancel(ticket_);
        ticket_ = kNoTicket;
    }

private:
    u32 zone_ = 0;
    LoadTicket ticket_ = kNoTicket;
};

} // namespace tt::world
