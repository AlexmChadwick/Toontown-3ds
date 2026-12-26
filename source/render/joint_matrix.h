#pragma once

#include <citro3d.h>

namespace tt::render {

// Both TTA attachments and JNT1 hands store row-major affine 3x4 keys.
// Their small per-frame deltas allow component-wise interpolation.
inline void jointMatrix(const float* ma, const float* mb, float blend, C3D_Mtx* out) {
    for (int row = 0; row < 3; row++) {
        const float* ra = ma + row * 4;
        const float* rb = mb + row * 4;
        out->r[row].x = ra[0] + (rb[0] - ra[0]) * blend;
        out->r[row].y = ra[1] + (rb[1] - ra[1]) * blend;
        out->r[row].z = ra[2] + (rb[2] - ra[2]) * blend;
        out->r[row].w = ra[3] + (rb[3] - ra[3]) * blend;
    }
    out->r[3] = FVec4_New(0.0f, 0.0f, 0.0f, 1.0f);
}

} // namespace tt::render
