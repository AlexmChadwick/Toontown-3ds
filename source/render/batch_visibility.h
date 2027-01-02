#pragma once
#include "render/batch_bounds.h"

namespace tt::render {

// Test the corner furthest into each half-space of the current eye.
// Even the furthest corner must be outside to reject the entire batch.
// Keep an extra half unit at the boundary for GPU transform rounding.
template<class Plane>
inline bool batchVisible(const BatchBounds& b, const Plane (&planes)[6]) {
    for (const auto& p : planes) {
        const float x = p.x < 0 ? b.lo[0] : b.hi[0];
        const float y = p.y < 0 ? b.lo[1] : b.hi[1];
        const float z = p.z < 0 ? b.lo[2] : b.hi[2];
        if (p.x*x + p.y*y + p.z*z + p.w < -0.5f) return false;
    }
    return true;
}

} // namespace tt::render
