// Check the street culling shortcut against explicit signed vertex extremes.
#include "render/placed_bounds.h"
#include "render/batch_visibility.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdint>

namespace {
struct Plane { float x, y, z, w; };
uint32_t state = 73;
float value(float scale) {
    state = state * 1664525u + 1013904223u;
    return (float(state >> 8) / 8388608.0f - 1.0f) * scale;
}
}

int main() {
    using namespace tt::render;
    unsigned checks = 0;
    for (int test = 0; test < 10000; ++test) {
        BatchBounds box = emptyBounds();
        Plane planes[6] = {{1,0,0,100}, {-1,0,0,100}, {0,1,0,80}, {0,-1,0,80}, {0,0,1,40}, {0,0,-1,40}};
        for (int piece = 0; piece < 3; ++piece) {
            float rows[12], scale[3], offset[3];
            for (int i = 0; i < 12; ++i) rows[i] = value(i >= 9 ? 800 : 16);
            for (int i = 0; i < 3; ++i) {
                offset[i] = value(40);
                scale[i] = value(0.0006f);
            }
            if (piece == 2) { // Cab door slides along the normalized X axis.
                rows[0] = std::cos(test * 0.01f);
                rows[1] = std::sin(test * 0.01f);
                rows[2] = 0;
            }
            const float travel = piece == 2 ? 3.5f : 0;
            const auto previous = box;
            includePlaced(box, rows, offset, scale, travel);
            for (int j = 0; j < 3; ++j) {
                assert(box.lo[j] <= previous.lo[j] && box.hi[j] >= previous.hi[j]);
            }
            for (int side = -1; side <= 1; ++side) for (int corner = 0; corner < 8; ++corner) {
                float p[3];
                for (int j = 0; j < 3; ++j) {
                    p[j] = rows[9 + j] + side * travel * rows[j];
                    for (int k = 0; k < 3; ++k) {
                        const int q = (corner & (1 << k)) ? 32767 : -32768;
                        p[j] += rows[3 * k + j] * (offset[k] + q * scale[k]);
                    }
                    assert(p[j] >= box.lo[j] - 0.01f && p[j] <= box.hi[j] + 0.01f);
                }
                if (std::fabs(p[0]) <= 100 && std::fabs(p[1]) <= 80 && std::fabs(p[2]) <= 40)
                    assert(batchVisible(box, planes));
                ++checks;
            }
        }
    }
    std::printf("Placed bounds: %u transformed corners, thick and thin walls, mirrors and sliding doors passed\n", checks);
}
