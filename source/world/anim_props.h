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
    // On every zone load: reads <zone>.tap when the zone has one and queues each kind's model
    // and clip on the shared AssetLoader (read on the place load frame they froze the loading
    // card 230 to 420 ms in Old Azahar).
    void setZone(uint32_t zoneId);
    // Departure movie: the .tap setZone(zoneId) will read, on the shared loader (world/file_ahead.h).
    void prefetch(uint32_t zoneId) const;
    // Every frame: swaps finished reads in and queues the next kinds. A kind draws once both
    // its model and clip are in.
    void pump();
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
    static constexpr int kKindsInFlight = 2; // leave the shared loader's other slots free
    enum class KindState : uint8_t { Queued, Loading, Ready, Failed };
    struct Kind {
        char stem[64] = {};
        render::Model model;
        render::Anim anim;
        LoadTicket modelTicket = kNoTicket, animTicket = kNoTicket;
        KindState state = KindState::Queued;
    };
    struct Instance {
        C3D_Mtx world;
        float x, y;
        C3D_FVec centre; // bounding sphere over every frame, world space (once the clip is in)
        float radius;
        float scale2; // largest squared column length of the 3x3
        uint8_t kind, track;
    };
    Kind kinds_[kMaxKinds];
    int numKinds_ = 0;
    Instance instances_[kMaxInstances];
    int count_ = 0;
    uint32_t zone_ = 0;  // file zone of the loaded set (a street branch or playground)
    bool parked_ = false; // inside an interior of zone_'s hood: kept, not drawn
    uint64_t queuedMs_ = 0;
    bool hold_ = false;
    float holdSeconds_ = 0.0f;
};

} // namespace tt::world
