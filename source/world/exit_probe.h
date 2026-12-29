#pragma once

#include "core/log.h"
#include "world/asset_loader.h"

namespace tt::world {

// A hint about file presence, never permission to travel. The main thread
// still resolves the real trigger and the destination loader opens live files.
class ExitProbe {
public:
    bool due(u32 now) const {
        return AssetLoader::available() && (!sampled_ || now - sampledAt_ >= 100);
    }

    void approach(u32 from, u32 to, u32 now, AssetLoader::ZoneCheck check) {
        sampled_ = true;
        sampledAt_ = now;
        if (from == from_ && to == to_) {
            // Do not keep polling storage while running against a wall.
            if (now - queuedAt_ > kMaxAge) release();
            return;
        }
        release();
        from_ = from;
        to_ = to;
        queuedAt_ = now;
        if (to && to != from) ticket_ = AssetLoader::requestZoneCheck(to, check);
    }

    // A stale, failed or unfinished probe must not delay a brief contact
    // or hide files installed since the probe. Fall back in the same frame.
    bool available(u32 from, u32 to, u32 now, AssetLoader::ZoneCheck check) {
        const bool ready = ticket_ && from == from_ && to == to_ && now - queuedAt_ <= kMaxAge &&
                           AssetLoader::poll(ticket_) == LoadStatus::Ready;
        cancel();
        if (ready) TT_LOG("place: checked zone %lu during approach", static_cast<unsigned long>(to));
        return ready || check(to);
    }

    void cancel() {
        release();
        sampled_ = false;
        from_ = to_ = 0;
    }

private:
    void release() {
        if (ticket_) AssetLoader::cancel(ticket_);
        ticket_ = kNoTicket;
    }

    static constexpr u32 kMaxAge = 1500; // ms, including the slower walk up to a door
    LoadTicket ticket_ = kNoTicket;
    u32 from_ = 0, to_ = 0, queuedAt_ = 0, sampledAt_ = 0;
    bool sampled_ = false;
};

} // namespace tt::world
