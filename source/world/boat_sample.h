#pragma once

#include "world/boat_paths.h"

namespace tt::world {

// The final point is sampled at the exact end of the Mopath, which can be
// less than one millisecond after the previous decisecond sample.
inline void sampleBoatPath(const float (*pts)[4], int count, float duration, float t, float* out) {
    if (t >= duration) {
        for (int k = 0; k < 4; ++k) out[k] = pts[count - 1][k];
        return;
    }
    if (t < 0) t = 0;
    const float step = t / kBoatPathStep;
    int i = static_cast<int>(step);
    if (i > count - 2) i = count - 2;
    const float f = i == count - 2
                        ? (t - i * kBoatPathStep) / (duration - i * kBoatPathStep)
                        : step - i;
    for (int k = 0; k < 4; ++k) out[k] = pts[i][k] + (pts[i + 1][k] - pts[i][k]) * f;
}

} // namespace tt::world
