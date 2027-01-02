#pragma once

#include <cmath>
#include <initializer_list>
#include <cstdint>

namespace tt::ui::controls {

// Two rows of three faces, with transparent gutters for bilinear filtering.
// The long home button uses the same capsule ends as the short destinations.
enum Face { Here, Go, Active, Away, Locked, Inactive, Count };
struct Sprite {
    int x, y, w, h, radius;
    uint32_t rim, top, mid, foot; // RGB
};
constexpr int kWidth = 128, kHeight = 64;
constexpr Sprite kFaces[Count] = {
    {1, 1, 36, 24, 12, 0x24566c, 0x93f6ff, 0x21cced, 0x0688b8},
    {39, 1, 36, 21, 10, 0x996014, 0xfffe94, 0xffec23, 0xf9a708},
    {78, 1, 48, 28, 7, 0x924807, 0xfff5a0, 0xffd741, 0xf6a520},
    {1, 33, 36, 24, 12, 0x705c49, 0xfff7e6, 0xe8d8c0, 0xb19c88},
    {39, 33, 36, 21, 10, 0x756451, 0xf1ebe1, 0xddd5c7, 0xb4a99c},
    {78, 33, 48, 25, 7, 0x511010, 0xc64335, 0x922720, 0x731710},
};

constexpr int spread(int x) { return (x & 1) | ((x & 2) << 1) | ((x & 4) << 2); }
constexpr int offset(int x, int y) {
    return ((y / 8) * (kWidth / 8) + x / 8) * 64 + spread(x) + 2 * spread(y);
}

inline uint32_t mix(uint32_t a, uint32_t b, float t) {
    if (t <= 0) return a;
    if (t >= 1) return b;
    uint32_t result = 0;
    for (int shift : {0, 8, 16}) {
        const float start = (a >> shift) & 255, end = (b >> shift) & 255;
        result |= uint32_t(start + (end - start) * t + 0.5f) << shift;
    }
    return result;
}

// Signed distance from the rounded silhouette. Compute once at UI setup.
// A bright, curved shoulder and a darker lower lip keep the labels legible.
inline uint32_t pixel(const Sprite& s, float x, float y) {
    const float r = s.radius;
    const float dx = std::fabs(x - s.w * 0.5f) - s.w * 0.5f + r;
    const float dy = std::fabs(y - s.h * 0.5f) - s.h * 0.5f + r;
    const float edge = r - (dx > 0 && dy > 0 ? std::sqrt(dx * dx + dy * dy) : (dx > dy ? dx : dy));
    if (edge <= -0.5f) return s.rim << 8;
    const float t = y / s.h;
    const uint32_t alpha = edge < 0.5f ? uint32_t((edge + 0.5f) * 255) : 255;
    uint32_t face = t < 0.52f ? mix(s.top, s.mid, t / 0.52f) : mix(s.mid, s.foot, (t - 0.52f) / 0.48f);
    if (t < 0.35f) face = mix(face, 0xffffff, (0.35f - t) * 1.55f);
    if (t > 0.84f) face = mix(face, s.rim, 0.4f);
    return (mix(s.rim, face, edge - 0.8f) << 8) | alpha;
}

inline void paint(uint32_t* out) {
    for (const Sprite& s : kFaces)
        for (int y = -1; y <= s.h; ++y)
            for (int x = -1; x <= s.w; ++x)
                out[offset(s.x + x, s.y + y)] = pixel(s, x + 0.5f, y + 0.5f);
}
} // namespace tt::ui::controls
