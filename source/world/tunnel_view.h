#pragma once

#include <cmath>
#include "world/collision.h"

namespace tt::world {

// Fixed movie camera in tunnel_origin space, shared by both travel directions.
struct TunnelView {
    Vec3 eye, target;
};

inline TunnelView tunnelView(float x, float y, float z, float heading) {
    const float angle = heading * (3.14159265f / 180.0f);
    return {{x - 20 * std::sin(angle), y + 20 * std::cos(angle), z + 12},
            {x, y, z + 2}};
}

} // namespace tt::world
