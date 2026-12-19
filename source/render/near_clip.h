#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>

namespace tt::render {

// TTM vertex, still in the quantized space expected by both static shaders.
struct ClipVertex {
    int16_t pos[3], pad, uv[2];
    uint8_t rgba[4];
};
static_assert(sizeof(ClipVertex) == 16);

// Clip one triangle against a plane expressed in quantized coordinates.
// Always interpolate from the inside endpoint so adjacent faces round a
// shared edge identically even when they traverse it in opposite directions.
template<class Plane>
unsigned clipTriangle(const Plane& plane, const ClipVertex v[3], ClipVertex out[6]) {
    float d[3];
    for (int i = 0; i < 3; ++i) {
        const auto* p = v[i].pos;
        d[i] = plane.x*p[0] + plane.y*p[1] + plane.z*p[2] + plane.w;
    }
    if (d[0] >= 0 && d[1] >= 0 && d[2] >= 0) {
        std::memcpy(out, v, 3 * sizeof(ClipVertex));
        return 3;
    }
    if (d[0] < 0 && d[1] < 0 && d[2] < 0) return 0;
    ClipVertex poly[4];
    unsigned count = 0;
    for (int i = 0, j = 2; i < 3; j = i++) {
        if ((d[i] > 0 && d[j] < 0) || (d[i] < 0 && d[j] > 0)) {
            const int a = d[i] > 0 ? i : j, b = d[i] > 0 ? j : i;
            const float t = d[a] / (d[a] - d[b]);
            auto mix = [t](int x, int y) { return std::lrint(x + t*(y - x)); };
            ClipVertex& p = poly[count++];
            for (int k = 0; k < 3; ++k) p.pos[k] = mix(v[a].pos[k], v[b].pos[k]);
            p.pad = 0;
            for (int k = 0; k < 2; ++k) p.uv[k] = mix(v[a].uv[k], v[b].uv[k]);
            for (int k = 0; k < 4; ++k) p.rgba[k] = mix(v[a].rgba[k], v[b].rgba[k]);
        }
        if (d[i] >= 0) poly[count++] = v[i];
    }
    if (count < 3) return 0;
    std::memcpy(out, poly, 3 * sizeof(ClipVertex));
    if (count == 3) return 3;
    out[3] = poly[0];
    out[4] = poly[2];
    out[5] = poly[3];
    return 6;
}

} // namespace tt::render
