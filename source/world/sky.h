// The hood sky (Hood.skyFile; romfs/baked/sky from tools/pipeline/bake_sky.py). Upstream parents it
// to the camera with a CompassEffect (world rotation, world Z 0), draws it first with no depth and
// no fog, and turns TT_sky's two cloud groups at h and -0.8 h (SkyUtil.cloudSkyTrack).
#pragma once

#include <3ds.h>
#include <citro3d.h>

#include "render/model.h"
#include "render/renderer.h"

namespace tt::world {

class Sky {
public:
    // Only at boot or after FrameBegin(SYNCDRAW), before drawing either eye:
    // replaces the previous sky immediately. No sky indoors, but the hood's models stay resident
    // (about 136 KB linear for TT_sky) so walking back out does not read them again (134 ms of
    // the street load frame in Old Azahar).
    void setZone(u32 zoneId, bool indoors);
    void update(float dt) { cloudH_ += dt * 0.25f; }
    // Fixed-camera autotest steps: clouds at their start heading, so Old/New grabs match.
    void holdClouds() { cloudH_ = 0.0f; }
    bool active() const { return dome_.loaded() && !hidden_; }
    // Horizon colour of the dome (0..1): the draw-distance fog fades into it.
    const float* horizon() const { return hidden_ ? kNoSkyClear : horizon_; }
    // fogged: Donald's Dock's white / underwater fog also covers its sky (DDHood.setWhiteFog).
    void draw(render::Renderer& renderer, const C3D_FVec& eye, bool fogged);
    void shutdown();

private:
    static constexpr float kNoSkyClear[3] = {0x6A / 255.0f, 0xB0 / 255.0f, 0xD9 / 255.0f}; // the old clear
    render::Model dome_, cloud1_, cloud2_;
    char name_[8] = {};
    bool world_ = false;
    bool hidden_ = false; // indoors: models kept, nothing drawn
    float horizon_[3] = {0x6A / 255.0f, 0xB0 / 255.0f, 0xD9 / 255.0f};
    float cloudH_ = 0.0f;
};

} // namespace tt::world
