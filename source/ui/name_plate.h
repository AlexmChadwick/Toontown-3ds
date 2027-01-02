#pragma once

#include <array>
#include <cstdint>

namespace tt::ui::plate {

// A 32 by 16 sticker in PICA RGBA4. Keep a constant eight-pixel cap
// at each end and stretch only the uniform columns in between.
constexpr int kCap = 8, kWidth = 32, kHeight = 16;
constexpr int spread(int x) { return (x & 1) | ((x & 2) << 1) | ((x & 4) << 2); }
constexpr int offset(int x, int y) {
    return ((y / 8) * (kWidth / 8) + x / 8) * 64 + spread(x) + 2 * spread(y);
}

constexpr uint16_t pixel(int x, int y) {
    // Work in half-pixels. The outer edge and inner rim share the same
    // curve. Keep the ink colour even at zero alpha for bilinear filtering.
    const int edge = x < kWidth / 2 ? x : kWidth - x - 1;
    const int dx = edge < kCap - 1 ? 2 * (kCap - edge) - 1 : 0;
    const int dy = 2 * y + 1 - kHeight;
    const int r2 = dx * dx + dy * dy;
    if (r2 >= 272) return 0x3350;
    if (r2 >= 225) return 0x3350 | ((272 - r2) * 12 / 47);
    if (r2 >= 196) return 0x446c;
    if (r2 >= 169) return 0x99cd;
    if (y >= 12) return 0xcdfd;
    return y < 8 ? 0xfffd : 0xeffd;
}

constexpr auto pixels() {
    std::array<uint16_t, kWidth * kHeight> texels{};
    for (int y = 0; y < kHeight; ++y)
        for (int x = 0; x < kWidth; ++x) texels[offset(x, y)] = pixel(x, y);
    return texels;
}

} // namespace tt::ui::plate
