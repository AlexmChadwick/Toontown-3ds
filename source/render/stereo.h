#pragma once

#ifndef TT_HOST_TEST
#include <citro3d.h>
#endif

namespace tt::render {

// Apply to a fresh right-handed Mtx_PerspTilt projection. In the tilted
// frame the horizontal pixel shift is 200 * (row.z - row.w / depth).
// Fix the range in screen space, so zooming into a scene cannot pull
// the two images farther apart. Depth and vertical placement stay intact.
inline void applyStereo(C3D_Mtx& projection, float slider, int eyeSign, float nearPlane) {
    if (!eyeSign || !(slider > 0.0f)) return;
    const float strength = slider < 1.0f ? slider : 1.0f;
    // At full slider each eye moves at most six logical pixels. The
    // shift changes sign at twice the near distance and is zero there.
    const float offset = eyeSign * strength * (6.0f / 200.0f);
    projection.r[1].z = offset;
    projection.r[1].w = 2.0f * nearPlane * offset;
}

} // namespace tt::render
