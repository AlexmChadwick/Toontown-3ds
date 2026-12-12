// Compare every submission against the uncached strip algorithm, including
// the actual map layout. No GPU, filesystem, or server required.
#include <cassert>
#include <chrono>
#include <initializer_list>
#include <cstdio>
#include <cstring>
#include "ui/theme.h"

struct Call {
    float x, y, z, width, height;
    u32 top, bottom;
};
static Call calls[512];
static unsigned count;
static volatile float sink;
static bool capture;
__attribute__((noinline)) static void C2D_DrawRectangle(float x, float y, float z, float w, float h,
                                                        u32 top, u32 left, u32 bottom, u32 right) {
    assert(top == left && bottom == right);
    if (capture) {
        assert(count < 512);
        calls[count++] = {x, y, z, w, h, top, bottom};
    } else {
        sink = x + y + z + w + h + float(top ^ bottom);
    }
}
static void C2D_DrawRectSolid(...) {}
static void C2D_DrawTriangle(...) {}
static void C2D_Flush() {}
static void C3D_SetScissor(...) {}
static void C2D_TextGetDimensions(...) {}
static void C2D_DrawText(...) {}
constexpr int GPU_SCISSOR_NORMAL = 1, GPU_SCISSOR_DISABLE = 0, C2D_WithColor = 1, C2D_AlignCenter = 2;
#include "ui/theme.cpp"

using namespace tt::ui::theme;
// Rounded-rectangle strips with corner radius r (r = half the short side gives a pill).
static void reference(float x, float y, float w, float h, float r, u32 top, u32 mid, u32 bottom, float knee, float z) {
    if (w <= 0 || h <= 0) return;
    const float rmax = (w < h ? w : h) * 0.5f;
    if (r > rmax) r = rmax;
    const int n = int(h / 1.5f) + 1;
    for (int i = 0; i < n; i++) {
        const float y0 = y + h * i / n, y1 = y + h * (i + 1) / n;
        const float dy = (y0 + y1) * 0.5f - (y + h * 0.5f);
        // Only the round ends are inset: the band of rows within r of the vertical centre is full width.
        float inset = 0.0f;
        const float over = fabsf(dy) - (h * 0.5f - r);
        if (over > 0.0f) inset = r - sqrtf(r * r - (over < r ? over * over : r * r));
        const u32 c0 = gradientAt(top, mid, bottom, knee, (y0 - y) / h);
        const u32 c1 = gradientAt(top, mid, bottom, knee, (y1 - y) / h);
        C2D_DrawRectangle(x + inset, y0, z, w - 2 * inset, y1 - y0, c0, c0, c1, c1);
    }
}

static void compare(float x, float y, float w, float h, float r, u32 a, u32 b, u32 c, float knee, float z) {
    count = 0;
    reference(x, y, w, h, r, a, b, c, knee, z);
    const unsigned expected = count;
    stripRound(x, y, w, h, r, a, b, c, knee, z);
    assert(count == 2 * expected);
    assert(std::memcmp(calls, calls + expected, expected * sizeof(Call)) == 0);
}

template<class Draw>
static double benchmark(Draw draw) {
    constexpr int frames = 20000;
    auto start = std::chrono::steady_clock::now();
    for (int frame = 0; frame < frames; ++frame) {
        for (int i = 0; i <= 8; ++i) {
            float x = i * 40 + 2, y = i == 8 ? 178 : 148;
            float w = i == 8 ? 76 : 36, h = i == 8 ? 21 : 24;
            const auto& c = kPills[i == 8 ? 0 : i == 0 ? 1 : 3];
            draw(x, y, w, h, h / 2, c.outline, c.outline, c.outline, 0.5f, 0.5f);
            draw(x+1.5f, y+1.5f, w-3, h-3, (h-3)/2, c.top, c.mid, c.bottom, 0.6f, 0.5f);
            float gh = (h - 3) * 0.3f;
            u32 g0 = mix(c.top, kWhite, 0.45f), g1 = mix(c.mid, kWhite, 0.08f);
            draw(x+h*0.3f, y+2.5f, w-h*0.6f, gh, gh/2, g0, mix(g0, g1, 0.5f), g1, 0.5f, 0.5f);
        }
    }
    return std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now()-start).count() / frames;
}

int main() {
    capture = true;
    for (int i = 0; i < 100; ++i) {
        for (int j = 0; j < 16; ++j)
            compare(j * 40.0f + 2, i + 0.25f, 30 + j, 24, 12, i, i+1, i+2, 0.6f, 0.5f + j * 0.01f);
        for (float h : {0.f, 1.f, 6.3f, 24.f, 25.5f, 52.f, 239.f})
            compare(2, 148, 6, h, 12, 0xfedcba98, kWhite, i, 0.25f, 0.5f);
    }
    capture = false;
    double before = benchmark(reference), after = benchmark(stripRound);
    std::printf("2300 identical draw sequences, cache %zu bytes, map strips %.3f -> %.3f us per host frame\n",
                sizeof(layers) + sizeof(nextLayer), before, after);
}
