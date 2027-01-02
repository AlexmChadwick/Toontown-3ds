// Host checks use the recording stub. The standalone 3DSX links the
// installed citro3d and compares against its actual matrix implementation.
#include "render/actor_matrix.h"
#include "render/hot_paths.h"
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace {
using tt::render::actorProduct;
constexpr unsigned kCases = 32768;
uint32_t state = 0xa1c90e3u;

float component() {
    state = state * 1664525u + 1013904223u;
    if (((state >> 17) & 7u) == 0) return state & 0x10000u ? -0.f : 0.f;
    const float magnitude = state & 0x8000u ? 2.f : .0001f;
    return (int(state >> 8) - 8388608) * (magnitude / 8388608.f);
}

void fill(C3D_Mtx& m, bool affine) {
    for (float& v : m.m) v = component();
    if (affine) m.r[3] = FVec4_New(0, 0, 0, 1);
}

bool same(const C3D_Mtx& a, const C3D_Mtx& b) {
    return std::memcmp(a.m, b.m, sizeof(a.m)) == 0;
}

unsigned compare() {
    for (unsigned i = 1; i <= kCases; ++i) {
        C3D_Mtx view, world, attach, reference, product;
        fill(view, false);
        fill(world, i & 1);
        fill(attach, true);
        if ((i & 7) == 0) Mtx_Identity(&world);
        if ((i & 7) == 1) Mtx_Identity(&attach);
        world.r[1].w *= 1200;
        attach.r[2].w *= 12;
        Mtx_Multiply(&reference, &world, &attach);
        actorProduct(product, world, attach);
        if (!same(reference, product)) return i;

        C3D_Mtx quantized;
        const float scale[3] = {component(), component(), component()};
        const float offset[3] = {component(), component(), component()};
        tt::render::dequantizeWorld(quantized.m, product.m, scale, offset);
        Mtx_Multiply(&reference, &view, &quantized);
        actorProduct(product, view, quantized);
        if (!same(reference, product)) return i;
    }
    return 0;
}

#ifdef __3DS__
constexpr unsigned kProducts = 16384;
C3D_Mtx left[8], right[8], result[8];

template<bool candidate>
uint64_t ticks() {
    const auto start = svcGetSystemTick();
    for (unsigned i = 0; i < kProducts; ++i) {
        const unsigned n = i & 7;
        if (candidate) actorProduct(result[n], left[n], right[n]);
        else Mtx_Multiply(&result[n], &left[n], &right[n]);
    }
    return svcGetSystemTick() - start;
}
#endif
} // namespace

int main() {
#ifdef __3DS__
    gfxInitDefault();
    consoleInit(GFX_TOP, nullptr);
#endif
    const unsigned bad = compare();
    if (bad) std::printf("FAIL actor product case %u\n", bad);
    else std::printf("PASS %u bit-identical actor matrices\n", 2 * kCases);
#ifdef __3DS__
    uint64_t original[6]{}, candidate[6]{};
    if (!bad) {
        for (auto& m : left) fill(m, false);
        for (auto& m : right) fill(m, true);
        ticks<false>();
        ticks<true>();
        std::puts("System ticks per 16384 products");
        std::puts("citro3d    actorProduct");
        for (unsigned i = 0; i < 6; ++i) {
            if (i & 1) candidate[i] = ticks<true>();
            original[i] = ticks<false>();
            if (!(i & 1)) candidate[i] = ticks<true>();
            std::printf("%9llu  %9llu\n", original[i], candidate[i]);
        }
    }
    if (FILE* f = std::fopen("sdmc:/3ds/toontown3ds/actor_product.txt", "w")) {
        std::fprintf(f, "matrices=%u failed_case=%u products_per_run=%u\n", 2 * kCases, bad, kProducts);
        for (unsigned i = 0; !bad && i < 6; ++i)
            std::fprintf(f, "citro3d=%llu actorProduct=%llu\n", original[i], candidate[i]);
        std::fclose(f);
    }
    std::puts("START to exit");
    while (aptMainLoop()) {
        hidScanInput();
        if (hidKeysDown() & KEY_START) break;
        gfxFlushBuffers();
        gfxSwapBuffers();
        gspWaitForVBlank();
    }
    gfxExit();
#endif
    return bad ? 1 : 0;
}
