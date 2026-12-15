// Check back-face eligibility on signed TTM data, with a double precision
// independent determinant for reflected placements and shifted stereo eyes.
#include "render/flat_facing.h"
#include <cassert>
#include <cstdio>
#include <algorithm>

namespace {
struct Model {
    struct Batch { unsigned flags = 0, firstIndex = 0, numIndices = 3; } b;
    float scale[3] = {1, 1, 1}, offset[3] = {};
    int16_t points[3][8] = {{-32768, 0, -32768}, {32767, 0, -32768}, {0, 0, 32767}};
    uint16_t idx[3] = {0,1,2};
    bool absolute = true;
    bool loaded() const { return true; }
    unsigned numVertices() const { return 3; }
    unsigned numTriangles() const { return 1; }
    unsigned numBatches() const { return 1; }
    const auto& batch(unsigned) const { return b; }
    bool absoluteIndices() const { return absolute; }
    const float* posScale() const { return scale; }
    const float* posOffset() const { return offset; }
    const void* vertices() const { return points; }
    const uint16_t* indices() const { return idx; }
};
uint32_t state = 42;
float rnd(float scale) {
    state = state * 1664525u + 1013904223u;
    return (float(state >> 8) / 8388608.0f - 1.0f) * scale;
}
}
int main() {
    using namespace tt::render;
    Model m;
    assert(isFrontSheet(m));
    m.b.flags = 1; assert(!isFrontSheet(m));
    m.b.flags = 2; assert(isFrontSheet(m));
    m.points[0][1] = 1; assert(!isFrontSheet(m));
    m.points[0][1] = 0;
    m.offset[1] = 0.1f; assert(!isFrontSheet(m));
    m.offset[1] = 0;
    m.scale[2] = -1; assert(!isFrontSheet(m));
    m.scale[2] = 1;
    std::swap(m.idx[1], m.idx[2]); assert(!isFrontSheet(m));
    std::swap(m.idx[1], m.idx[2]);
    m.idx[1] = 0; assert(!isFrontSheet(m));
    m.idx[1] = 3; assert(!isFrontSheet(m));
    m.idx[1] = 1; m.absolute = false; assert(!isFrontSheet(m));
    m.absolute = true; m.b.numIndices = 2; assert(!isFrontSheet(m));
    m.b.numIndices = 3; m.b.firstIndex = ~0u; assert(!isFrontSheet(m));
    float standard[12] = {1,0,0, 0,1,0, 0,0,1, 10,10,10};
    auto plane = FlatFacing::fromRows(standard);
    assert(plane.behind(10,13,10) && !plane.behind(10,12,10) && !plane.behind(10,-99,10));
    standard[0] = -1;
    assert(FlatFacing::fromRows(standard).behind(10,-99,10));
    standard[0] = 0;
    assert(!FlatFacing::fromRows(standard).behind(10,-99,10));
    unsigned rejected = 0;
    for (int i = 0; i < 120000; ++i) {
        float r[12];
        for (int j = 0; j < 12; ++j) r[j] = rnd(j < 9 ? 30 : 1500);
        auto f = FlatFacing::fromRows(r);
        const float x = rnd(1500), y = rnd(1500), z = rnd(1500);
        if (!f.behind(x,y,z)) continue;
        ++rejected;
        for (double eye : {-1.0, 1.0}) {
            double a[3], b[3], c[3];
            const double cam[3] = {x + eye*0.3, y - eye*0.3, z + eye*0.3};
            for (int j = 0; j < 3; ++j) {
                a[j] = r[j+9] - cam[j];
                b[j] = a[j] + r[j];
                c[j] = a[j] + r[j+6];
            }
            const double det = a[0]*(b[1]*c[2]-b[2]*c[1]) + a[1]*(b[2]*c[0]-b[0]*c[2]) +
                               a[2]*(b[0]*c[1]-b[1]*c[0]);
            assert(det > 0);
        }
    }
    assert(rejected > 50000 && rejected < 70000);
    printf("flat facing: %u rejected placements checked in both eyes, fallback cases passed\n", rejected);
}
