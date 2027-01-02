#pragma once

#include "world/collision.h"

namespace tt::world {

// The drop card lies in local XY. Shear just Z to keep its original footprint,
// even on a ramp. A steep or degenerate plane is not a suitable receiver.
struct ShadowSlope {
    float x, y;

    static ShadowSlope fromNormal(Vec3 normal) {
        if ((normal.x == 0 && normal.y == 0) || normal.z * normal.z < 0.8f) return {0, 0};
        const float inv = -1.0f / normal.z;
        return {normal.x * inv, normal.y * inv};
    }
};

// Smoothed network feet can briefly pass below paving or be a jump above
// it. Never move the avatar or project onto an unrelated storey.
inline ShadowSlope projectRemoteShadow(const CollisionWorld& world, float* xyzs) {
    bool found;
    Vec3 normal;
    const float z = world.groundHeight(xyzs[0], xyzs[1], xyzs[2], &found, 0.25f, &normal);
    if (!found || xyzs[2] - z > 5.0f) return {0, 0};
    xyzs[2] = z;
    return ShadowSlope::fromNormal(normal);
}

} // namespace tt::world
