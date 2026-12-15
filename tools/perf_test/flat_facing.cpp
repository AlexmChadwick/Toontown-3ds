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
    bool absolute = true, present = true;
    bool loaded() const { return present; }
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
struct Sign : Model {
    Batch layers[3] = {{1,0,3},{0,0,3},{0,3,3}};
    int16_t sheet[6][8] = {{0,-3,0},{1,-3,0},{0,-3,1},{0,4,0},{1,4,0},{0,4,1}};
    uint16_t order[6] = {0,1,2,3,4,5};
    unsigned numVertices() const { return 6; }
    unsigned numTriangles() const { return 2; }
    unsigned numBatches() const { return 3; }
    const auto& batch(unsigned i) const { return layers[i]; }
    const void* vertices() const { return sheet; }
    const uint16_t* indices() const { return order; }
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
    Sign sign;
    sign.offset[1] = 1;
    // Y planes 8 and 15. A view from between them still sees a layer.
    const auto check = [&](unsigned first) { return FlatFacing::sign(sign, first, standard); };
    assert(!check(1).behind(10,11,10) && !check(1).behind(10,17,10) && check(1).behind(10,18,10));
    assert(!check(0).behind(10,100,10)); // double sided
    assert(!check(2).behind(10,100,10) && !check(~0u).behind(10,100,10));
    sign.sheet[4][1] = 3;
    assert(!check(1).behind(10,100,10)); // slanted
    sign.sheet[4][1] = 4;
    std::swap(sign.order[4], sign.order[5]);
    assert(!check(1).behind(10,100,10));
    std::swap(sign.order[4], sign.order[5]);
    sign.scale[1] = -2;
    assert(!check(1).behind(10,19,10) && check(1).behind(10,20,10));
    sign.scale[1] = 1;
    Model icon, lights[5];
    icon.offset[1] = 6;
    for (int i = 0; i < 5; ++i) {
        lights[i].offset[1] = -1;
        lights[i].scale[1] = 0.5f;
        for (auto& point : lights[i].points) point[1] = i - 2;
    }
    const auto cab = [&]() { return FlatFacing::cabDecals(icon, lights, standard); };
    // Lamps at world Y 8..10, icon at 16. Keep the two-unit stereo margin.
    assert(!cab().behind(10,14,10) && !cab().behind(10,18,10) && cab().behind(10,19,10));
    lights[4].scale[1] = -2; // last lamp moves to 5
    assert(cab().behind(10,19,10));
    lights[4].scale[1] = 5; // last lamp moves to 19, beyond the icon
    assert(!cab().behind(10,21,10) && cab().behind(10,22,10));
    lights[4].scale[1] = 0.5f;
    const auto disabled = [&]() { assert(!cab().behind(10,100,10)); };
    icon.present = false; disabled(); icon.present = true;
    icon.absolute = false; disabled(); icon.absolute = true;
    for (auto& light : lights) {
        const auto original = light;
        light.present = false; disabled(); light = original;
        light.b.flags = 1; disabled(); light = original;
        light.b.firstIndex = ~0u; disabled(); light = original;
        light.points[0][1]++; disabled(); light = original;
        std::swap(light.idx[1], light.idx[2]); disabled(); light = original;
        light.offset[1] = INFINITY; disabled(); light = original;
        light.scale[0] = NAN; disabled(); light = original;
    }
    // A legacy lamp may have several batches. Its last batch alone can
    // set the cutoff or disable the fast path for the entire group.
    Sign multiIcon, multiLights[5];
    multiIcon.layers[0].flags = 0;
    for (auto& light : multiLights) light.layers[0].flags = 0;
    multiLights[4].offset[1] = 8;
    const auto multi = [&]() { return FlatFacing::cabDecals(multiIcon, multiLights, standard); };
    assert(!multi().behind(10,24,10) && multi().behind(10,25,10));
    multiLights[4].layers[2].flags = 1;
    assert(!multi().behind(10,100,10));
    auto plane = FlatFacing::fromRows(standard);
    assert(plane.behind(10,13,10) && !plane.behind(10,12,10) && !plane.behind(10,-99,10));
    standard[0] = -1;
    assert(!cab().behind(10,6,10) && cab().behind(10,5,10));
    assert(!check(1).behind(10,6,10) && check(1).behind(10,5,10));
    assert(FlatFacing::fromRows(standard).behind(10,-99,10));
    standard[0] = 0;
    assert(!cab().behind(10,-99,10) && !cab().behind(10,99,10));
    assert(!FlatFacing::fromRows(standard).behind(10,-99,10));
    unsigned rejected = 0, rejectedSigns = 0, rejectedCabs = 0;
    for (int i = 0; i < 120000; ++i) {
        float r[12];
        for (int j = 0; j < 12; ++j) r[j] = rnd(j < 9 ? 30 : 1500);
        auto f = FlatFacing::fromRows(r);
        const float x = rnd(1500), y = rnd(1500), z = rnd(1500);
        auto checkLayer = [&](double layer) {
            for (double eye : {-1.0, 1.0}) {
                const double cam[] = {x + eye*0.3, y - eye*0.3, z + eye*0.3};
                double a[3], b[3], c[3];
                for (int j = 0; j < 3; ++j) {
                    a[j] = r[j+9] + layer*r[j+3] - cam[j];
                    b[j] = a[j] + r[j];
                    c[j] = a[j] + r[j+6];
                }
                const double det = a[0]*(b[1]*c[2]-b[2]*c[1]) + a[1]*(b[2]*c[0]-b[0]*c[2]) +
                                   a[2]*(b[0]*c[1]-b[1]*c[0]);
                assert(det > 0);
            }
        };
        if (FlatFacing::sign(sign, 1, r).behind(x,y,z)) {
            ++rejectedSigns;
            checkLayer(-2);
            checkLayer(5);
        }
        if (FlatFacing::cabDecals(icon, lights, r).behind(x,y,z)) {
            ++rejectedCabs;
            checkLayer(6);
            for (int j = 0; j < 5; ++j) checkLayer(-2 + j*0.5);
        }
        if (f.behind(x,y,z)) {
            ++rejected;
            checkLayer(0);
        }
    }
    assert(rejected > 50000 && rejected < 70000);
    assert(rejectedSigns > 50000 && rejectedSigns < 70000);
    assert(rejectedCabs > 50000 && rejectedCabs < 70000);
    printf("cab decals: %u rejected groups checked across six planes in both eyes\n", rejectedCabs);
    printf("sign facing: %u pairs behind both eyes on both planes\n", rejectedSigns);
    printf("flat facing: %u rejected placements checked in both eyes, fallback cases passed\n", rejected);
}
