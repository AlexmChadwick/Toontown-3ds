// Animated DNA props that move in the stock client on this server (no holidays run):
// GenericAnimatedProp street props (Dreamland / Melodyland / Donald's Dock / Brrrgh / TTC
// hydrants, mailboxes and trash cans that loop their DNA anim), the TTC Toon HQ periscope
// and telescope (HQPeriscopeAnimatedProp / HQTelescopeAnimatedProp frame-range tracks), each
// playground pet shop's window fish (PetShopFishAnimatedProp) and Dreamland's sleeping hydrant
// (SleepingHydrantAnimatedProp's z-scale bob, baked as a loop).
// tools/pipeline/anim_props.py takes their geometry out of the static zone and writes
// data/animprops/<stem>.ttm + .tta and data/zones/<zone>.tap; the interactive props stay static
// (posed at idle0 frame 0, as InteractiveAnimatedProp.enter does without a holiday).
#pragma once

#include <citro3d.h>
#include <cstdint>

#include "render/anim.h"
#include "render/model.h"
#include "world/asset_loader.h"

namespace tt::render {
class Renderer;
}

namespace tt::world {

class AnimProps {
public:
    // On every zone load: reads <zone>.tap when the zone has one.
    void setZone(uint32_t zoneId, bool stream = false);
    // Poll under the loading card. An interrupted transition can force the
    // synchronous path, so partially initialized props never enter a draw.
    bool finishLoading(bool force = false);
    // Draws the nearest in-view props inside the profile draw distance, at most kMaxDrawn and
    // kTriangleBudget triangles (a Dreamland trash can is 1,368; the chunks no longer hold them).
    // The phase comes from nowMs, except while holdTime is set (fixed-camera autotest steps).
    void draw(render::Renderer& renderer, float eyeX, float eyeY, uint32_t nowMs);
    // Pin every prop to one clock. Fixed-camera autotest steps use this so Old and New grabs
    // share a frame: the pet-shop fish loop otherwise drifts between runs (ttc_tree tile SSIM).
    void holdTime(float seconds);
    void releaseTime();
    void shutdown();

private:
    static constexpr int kMaxKinds = 8;
    static constexpr int kMaxInstances = 64;
    static constexpr int kMaxDrawn = 10;
    static constexpr u32 kTriangleBudget = 6000;
    struct Kind {
        char stem[64] = {};
        render::Model model;
        render::Anim anim;
        LoadTicket mesh = kNoTicket, clip = kNoTicket;
        bool valid = false;
    };
    struct Instance {
        C3D_Mtx world;
        float x, y;
        C3D_FVec centre; // bounding sphere over every frame, world space
        float radius;
        uint8_t kind, track;
    };
    Kind kinds_[kMaxKinds];
    int numKinds_ = 0;
    Instance instances_[kMaxInstances];
    int count_ = 0;
    uint32_t zone_ = 0;
    bool loading_ = false;
    bool hold_ = false;
    float holdSeconds_ = 0.0f;
};

} // namespace tt::world
