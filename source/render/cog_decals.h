#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>

namespace tt::render {

// The elevator source art lays its floor lights, department icon and kick
// plates in (or 0.01 from) the plane of the cab behind them. Each TTM has its
// own quantization, so the depth test picks a different winner per pixel and
// per camera. Lift them toward the viewer (local -Y) once at load. An offset
// keeps its size with distance, unlike a depth bias, which would show an icon
// through the closed doors of a far cab.
constexpr float kCogDecalLift = 0.03f;

// The kick plates stand on the jamb plane, one each side of the door opening.
// The sill spans the opening on the same plane and stays put.
inline bool cogKickPlate(const float p[3][3]) {
    for (int i = 0; i < 3; ++i)
        if (std::fabs(p[i][1] - 0.8f) > 0.002f || p[i][2] > 0.8f || std::fabs(p[i][0]) < 3.99f ||
            (p[i][0] > 0) != (p[0][0] > 0)) return false;
    return true;
}

// `vertices` is the 16-byte TTM vertex array. Kick plate corners are not
// shared with any other face of the cab.
inline void separateCogDecals(const char* path, uint8_t* vertices, uint32_t numVertices, const uint16_t* indices,
                              uint32_t numIndices, bool absolute, const float* scale, float* offset, float* lo,
                              float* hi) {
    const char* name = strstr(path, "/cogbldg/");
    if (!name) return;
    name += sizeof("/cogbldg/") - 1;
    if (!strncmp(name, "elevator_floor_light_", 21) || !strncmp(name, "cog_icon_", 9)) {
        offset[1] -= kCogDecalLift;
        lo[1] -= kCogDecalLift;
        hi[1] -= kCogDecalLift;
        return;
    }
    if (strcmp(name, "elevator_cab.ttm") && strcmp(name, "hqelev_factory_frame.ttm")) return;
    if (!absolute || !(scale[1] > 0)) return;
    const long target = lrintf((0.8f - kCogDecalLift - offset[1]) / scale[1]);
    if (target < INT16_MIN || target > INT16_MAX) return;
    const auto lifted = static_cast<int16_t>(target);
    for (uint32_t i = 0; i + 2 < numIndices; i += 3) {
        float p[3][3];
        bool valid = true;
        for (int c = 0; c < 3 && valid; ++c) {
            valid = indices[i + c] < numVertices;
            if (!valid) break;
            int16_t q[3];
            memcpy(q, vertices + 16 * indices[i + c], sizeof(q));
            for (int k = 0; k < 3; ++k) p[c][k] = q[k] * scale[k] + offset[k];
            // A corner shared with the other half of the plate has already moved.
            if (q[1] == lifted) p[c][1] = 0.8f;
        }
        if (!valid || !cogKickPlate(p)) continue;
        for (int c = 0; c < 3; ++c) memcpy(vertices + 16 * indices[i + c] + 2, &lifted, sizeof(lifted));
    }
}

} // namespace tt::render
