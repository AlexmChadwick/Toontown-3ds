// Exercise both rounded focus frames and filled corners with the host stubs.
// The reference uses the original independent endpoint calculations.
#include <cassert>
#include <cmath>
#include <cstdio>
#include "ui/theme.h"

struct Point {
    float x, y;
};
struct Triangle {
    Point a, b, c;
};
static Triangle triangles[64];
static int count, trigCalls;
constexpr u32 color = 0xff998877;
constexpr float depth = 0.9f;

static void C2D_DrawTriangle(float x0, float y0, u32 c0, float x1, float y1, u32 c1, float x2, float y2, u32 c2, float z) {
    assert(count < 64 && c0 == color && c1 == color && c2 == color && z == depth);
    triangles[count++] = {{x0, y0}, {x1, y1}, {x2, y2}};
}
static void C2D_DrawRectSolid(...) {}
static void C2D_DrawRectangle(...) {}
static void C2D_Flush() {}
static void C3D_SetScissor(...) {}
static void C2D_TextGetDimensions(...) {}
static void C2D_DrawText(...) {}
constexpr int GPU_SCISSOR_NORMAL = 1, GPU_SCISSOR_DISABLE = 0, C2D_WithColor = 1, C2D_AlignCenter = 2;
static float trackCos(float angle) { ++trigCalls; return cosf(angle); }
static float trackSin(float angle) { ++trigCalls; return sinf(angle); }
#define cosf trackCos
#define sinf trackSin
#include "ui/theme.cpp"
#undef cosf
#undef sinf

static void check(const Triangle& got, Point a, Point b, Point c) {
    assert(got.a.x == a.x && got.a.y == a.y);
    assert(got.b.x == b.x && got.b.y == b.y);
    assert(got.c.x == c.x && got.c.y == c.y);
}

static void compare(float x, float y, float w, float h, float r, float t) {
    count = 0;
    if (t > 0) tt::ui::theme::roundRing(x, y, w, h, r, t, color, depth);
    else tt::ui::theme::roundRect(x, y, w, h, r, color, depth);
    assert(count == (t > 0 ? 64 : 16));
    r = fmaxf(t, fminf(r, fminf(w, h) * 0.5f));
    int n = 0;
    const int segments = t > 0 ? 8 : 4;
    for (int k = 0; k < 4; ++k) {
        const float sx = k & 1 ? 1 : -1, sy = k & 2 ? 1 : -1;
        const Point center{sx < 0 ? x + r : x + w - r, sy < 0 ? y + r : y + h - r};
        auto vertex = [&](int i, float radius) {
            const float angle = 1.5707963f * i / segments;
            return Point{center.x + sx * cosf(angle) * radius, center.y + sy * sinf(angle) * radius};
        };
        for (int i = 0; i < segments; ++i) {
            if (t > 0) {
                check(triangles[n++], vertex(i, r), vertex(i + 1, r), vertex(i, r - t));
                check(triangles[n++], vertex(i, r - t), vertex(i + 1, r), vertex(i + 1, r - t));
            } else {
                check(triangles[n++], center, vertex(i, r), vertex(i + 1, r));
            }
        }
    }
    assert(n == count);
}

int main() {
    compare(0, 146, 40, 28, 14, 1);
    const int cold = trigCalls;
    for (int i = 0; i < 512; ++i) {
        const float x = i * 0.625f - 2, y = i * 0.375f;
        const float w = 10 + i % 67, h = 8 + i % 27, r = 1 + (i % 43) * 0.5f;
        compare(x, y, w, h, r, 0);
        compare(x - 2, y - 2, w + 4, h + 4, r + 2, 1);
        compare(x - 1, y - 1, w + 2, h + 2, r + 1, 2);
    }
    assert(trigCalls == cold);
    std::printf("512 rounded highlights matched, %d cold trig calls, zero warm calls\n", cold);
}
