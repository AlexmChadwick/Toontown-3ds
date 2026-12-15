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

} // namespace tt::render
