#pragma once

#include <cmath>
#include "world/collision.h"

namespace tt::world {

// DistributedDoor.avatarExitTrack, in door_origin space.
constexpr float kDoorWalkX = -1.5f;
constexpr float kDoorWalkY = -6.0f;

struct DoorWalk {
    float heading, endX;
};

// A camera ray can hit trim on the way out and see open space inside a building.
// Test the player's actual endpoint once on arrival, before starting the movie.
inline DoorWalk exteriorDoorWalk(const CollisionWorld& cw, float x, float y, float z, float h, int doorIndex) {
    if (!cw.loaded()) return {h, kDoorWalkX};
    const float rad = h * (3.14159265358979323846f / 180.0f);
    const float c = cosf(rad), s = sinf(rad);
    auto clear = [&](float lx, float sign, float reach) {
        const float wx = x + sign * (lx * c - kDoorWalkY * s);
        const float wy = y + sign * (lx * s + kDoorWalkY * c);
        bool found;
        const float floor = cw.groundHeight(wx, wy, z + kFloorOffset, &found);
        if (!found || fabsf(floor - z) > reach) return false;
        const Vec3 feet{wx, wy, floor + kFloorOffset};
        const Vec3 p = cw.slideCapsule(feet, kToonRadius, 2 * kToonRadius, {});
        const float dx = p.x - wx, dy = p.y - wy;
        if (dx * dx + dy * dy >= .1f * .1f) return false;
        int hit;
        return !cw.triggersAt({wx, wy, feet.z + kToonRadius - .1f}, kToonRadius * 1.04f, &hit, 1);
    };
    // Shops can have steps down to the street. Indexed HQ and kart doors
    // land near threshold height, even with a lower deck under the building.
    const float reach = doorIndex < 0 ? kFloorReach + kFloorOffset : kToonRadius;
    if (clear(kDoorWalkX, 1, reach)) return {h, kDoorWalkX};
    // Ease towards the centre if a post clips the outer edge of the path.
    if (clear(kDoorWalkX + 1, 1, reach)) return {h, kDoorWalkX + 1};
    // Old bakes can point inwards. Require clear ground near threshold height
    // before reversing, so a lower deck beneath the building never wins.
    if (clear(kDoorWalkX, -1, kToonRadius)) return {h > 0 ? h - 180 : h + 180, kDoorWalkX};
    return {h, kDoorWalkX};
}

} // namespace tt::world
