#pragma once

#include <cmath>
#include "render/batch_bounds.h"

namespace tt::render {

// Accumulate world bounds of immutable placed pieces. The three axes and
// translation have the same order as the street bake. Include both int16
// extremes and the whole travel of a moving part. Test each eye separately.
inline void includePlaced(BatchBounds& out, const float rows[12], const float offset[3],
                          const float scale[3], float travel = 0.0f) {
    for (int j = 0; j < 3; ++j) {
        float center = rows[9 + j], radius = travel;
        for (int k = 0; k < 3; ++k) {
            const float axis = rows[3 * k + j];
            center += axis * offset[k];
            radius += std::fabs(axis * scale[k]) * 32768.0f;
        }
        if (center - radius < out.lo[j]) out.lo[j] = center - radius;
        if (center + radius > out.hi[j]) out.hi[j] = center + radius;
    }
}

inline BatchBounds emptyBounds() {
    return {{1e30f, 1e30f, 1e30f}, {-1e30f, -1e30f, -1e30f}};
}

// Use forward depth, never radial distance. A piece near the edge of
// the display can still be in front of the fog despite its longer ray.
// The normalized near plane faces into the scene and is shared by both
// eyes. Measuring from the plane leaves one extra near distance of slack.
template<class Plane>
inline bool beyondDetail(const BatchBounds& box, const Plane& near, float distance) {
    const float x = near.x < 0 ? box.hi[0] : box.lo[0];
    const float y = near.y < 0 ? box.hi[1] : box.lo[1];
    const float z = near.z < 0 ? box.hi[2] : box.lo[2];
    return near.x*x + near.y*y + near.z*z + near.w > distance + 0.5f;
}

} // namespace tt::render
