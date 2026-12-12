// Held gag tracks are CPU data, shared by Toons with the same torso and clip.
#pragma once

#include <cstdio>
#include <cstring>

#include "world/toon_anim.h"

namespace tt::world {

template<class Track> class BattleHands {
public:
    const Track* get(const char* torso, ToonAnim anim, uint32_t attackStart, uint32_t now) {
        // The movie can start after this frame's Toon poses have been applied.
        // Idle and locomotion have no baked hand tracks. Wait for the gag pose.
        if (!torso || !*torso || anim < 0 || anim >= kAnimCount ||
            anim == kAnimNeutral || anim == kAnimWalk || anim == kAnimRun) return nullptr;

        Slot* best = &slots_[0];
        for (auto& slot : slots_) {
            if (slot.anim == anim && !std::strcmp(slot.torso, torso)) {
                slot.lastUsed = now;
                if (slot.track.loaded()) return &slot.track;
                // A missing file gets one attempt per attack, including stereo draws.
                if (slot.attempt == attackStart) return nullptr;
                best = &slot;
                break;
            }
            if (!slot.torso[0] || (best->torso[0] && now - slot.lastUsed > now - best->lastUsed))
                best = &slot;
        }

        if (std::strlen(torso) >= sizeof(best->torso)) return nullptr;
        std::strcpy(best->torso, torso);
        best->anim = anim;
        best->attempt = attackStart;
        best->lastUsed = now;
        char path[96];
        std::snprintf(path, sizeof(path), "sdmc:/3ds/toontown3ds/data/toon/%s_%s.jnt", torso, kToonAnimNames[anim]);
        best->track.unload();
        return best->track.load(path) ? &best->track : nullptr;
    }

    void clear() {
        for (auto& slot : slots_) {
            slot.track.unload();
            slot.torso[0] = '\0';
        }
    }

private:
    struct Slot {
        char torso[24] = {}; // ToonPart::key
        ToonAnim anim = kAnimNeutral;
        uint32_t attempt = 0;
        uint32_t lastUsed = 0;
        Track track;
    };
    Slot slots_[6] = {};
};

} // namespace tt::world
