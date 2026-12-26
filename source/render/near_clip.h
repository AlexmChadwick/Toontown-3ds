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

inline int64_t normalComponent(const ClipVertex& a, const ClipVertex& b, const ClipVertex& c, int axis) {
    const int x = (axis + 1) % 3, y = (axis + 2) % 3;
    const int64_t dx = b.pos[x] - a.pos[x], dy = b.pos[y] - a.pos[y];
    return dx * (c.pos[y] - a.pos[y]) - dy * (c.pos[x] - a.pos[x]);
}

inline bool hasArea(const ClipVertex& a, const ClipVertex& b, const ClipVertex& c) {
    return normalComponent(a, b, c, 0) || normalComponent(a, b, c, 1) || normalComponent(a, b, c, 2);
}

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
        if (!hasArea(v[0], v[1], v[2])) return 0;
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
    // Rounding can fold either fan half back across a retained edge.
    // Compare signs in the source triangle's largest projection. Multiplying
    // two full-range cross components could overflow even int64_t.
    int axis = 0;
    int64_t source = 0;
    for (int k = 0; k < 3; ++k) {
        const auto component = normalComponent(v[0], v[1], v[2], k);
        if (std::abs(component) > std::abs(source)) {
            axis = k;
            source = component;
        }
    }
    if (!source) return 0;
    unsigned n = 0;
    for (unsigned i = 2; i < count; ++i) {
        const auto area = normalComponent(poly[0], poly[i-1], poly[i], axis);
        if (!area || (area < 0) != (source < 0)) continue;
        out[n++] = poly[0];
        out[n++] = poly[i-1];
        out[n++] = poly[i];
    }
    return n;
}

} // namespace tt::render
