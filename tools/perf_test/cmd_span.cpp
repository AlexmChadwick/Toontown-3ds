// Host check of render/cmd_span: commands laid out exactly as libctru's GPUCMD_Add writes
// them (first parameter, header, remaining parameters, pad to an even word count).
#include "render/cmd_span.h"

#include <cassert>
#include <cstdio>
#include <vector>

namespace {

using Words = std::vector<uint32_t>;
using tt::render::checkModelSpan;
using tt::render::SpanCheck;

constexpr uint32_t kTint = 9;

uint32_t header(bool incremental, uint32_t mask, uint32_t reg, uint32_t params) {
    return (incremental ? 1u << 31 : 0u) | (params - 1) << 20 | (mask & 0xF) << 16 | (reg & 0x3FF);
}

void add(Words& w, uint32_t reg, const uint32_t* p, uint32_t n, bool incremental = false, uint32_t mask = 0xF) {
    w.push_back(p[0]);
    w.push_back(header(incremental, mask, reg, n));
    for (uint32_t k = 1; k < n; ++k) w.push_back(p[k]);
    if ((n - 1) & 1) w.push_back(0);
}

void write(Words& w, uint32_t reg, uint32_t v, uint32_t mask = 0xF) { add(w, reg, &v, 1, false, mask); }

void uniform(Words& w, uint32_t first, uint32_t count, bool f32 = true) {
    write(w, 0x2C0, (f32 ? 0x80000000u : 0u) | first);
    std::vector<uint32_t> data(count * (f32 ? 4 : 3), 0x3F800000u);
    add(w, 0x2C1, data.data(), uint32_t(data.size()));
}

// The state groups citro3d emits for a batch (texture optional), then C3D_DrawElements.
void batch(Words& w, bool texture, bool state, bool buffers = true) {
    if (state) {
        const uint32_t effect[8] = {};
        write(w, 0x040, 0);                // cull
        uint32_t depth[2] = {1, 2};
        add(w, 0x04D, depth, 2, true);     // depth map scale, offset
        write(w, 0x06D, 1);
        for (uint32_t reg : {0x061u, 0x062u, 0x06Au, 0x118u, 0x130u}) write(w, reg, 0);
        write(w, 0x126, 0, 8);             // depth part of GAS_DELTAZ_DEPTH (C3Di_EffectBind)
        add(w, 0x100, effect, 8, true);    // colour op .. depth / colour mask
        uint32_t env[5] = {};
        add(w, 0x0C0, env, 5, true);       // texenv 0
        if (texture) {
            uint32_t tex[4] = {};
            add(w, 0x082, tex, 4, true);   // dim, param, lod, addr1
            write(w, 0x08E, 0);            // type
            write(w, 0x080, 0x10001, 0xB); // unit config with cache clear
        }
        uint32_t attrib[3] = {0, 0, 0};
        if (buffers) add(w, 0x200, attrib, 3, true); // buffers location, formats
        uniform(w, kTint, 1);
    }
    write(w, 0x25E, 0x300, 2);
    write(w, 0x25F, 1);
    write(w, 0x227, 0x1234);
    write(w, 0x228, 6);
    write(w, 0x22A, 0);
    write(w, 0x229, 0x100, 2);
    write(w, 0x253, 0x100, 2);
    write(w, 0x245, 0, 1);
    write(w, 0x22F, 1);
    write(w, 0x245, 1, 1);
    write(w, 0x229, 0, 2);
    write(w, 0x253, 0, 2);
    write(w, 0x231, 1);
    write(w, 0x25E, 0, 8);
    write(w, 0x25E, 0, 8);
}

uint32_t refused(const Words& w, bool needTexture = true, bool needBuffers = true) {
    SpanCheck c;
    const bool ok = checkModelSpan(w.data(), uint32_t(w.size()), kTint, needTexture, &c, needBuffers);
    assert(ok == (c.refusedReg == 0));
    return c.refusedReg;
}

} // namespace

int main() {
    // A chunk: two textured batches (the second changes only texture and tint), then an
    // untextured one.
    Words w;
    batch(w, true, true);
    batch(w, true, false);
    batch(w, false, true);
    SpanCheck c;
    assert(checkModelSpan(w.data(), uint32_t(w.size()), kTint, true, &c));
    assert(c.draws == 3 && c.refusedReg == 0);
    assert(checkModelSpan(nullptr, 0, kTint, true, &c) && c.draws == 0); // a pass with no batches

    // Truncated and malformed words.
    Words cut(w.begin(), w.end() - 1);
    assert(refused(cut) == 0xFFFF);
    Words bad = w;
    bad[1] |= 1u << 28; // reserved header bit
    assert(refused(bad) == 0xFFFF);

    // Registers outside the allowlist: framebuffer, command list, fog, texenv 1, unit 1.
    for (uint32_t reg : {0x116u, 0x11Cu, 0x238u, 0x0E0u, 0x0E1u, 0x0C8u, 0x091u, 0x2CBu, 0x232u, 0x124u, 0x0E6u}) {
        Words x = w;
        write(x, reg, 0);
        assert(refused(x) == reg);
    }
    // An incremental run that walks off the allowlist (texenv 0 into the next stage).
    {
        Words x;
        uint32_t env[9] = {};
        add(x, 0x0C0, env, 9, true);
        assert(refused(x) == 0x0C5);
    }

    // Uniforms: the model view (c4) or projection (c0) in the span, f24 shader constants.
    {
        Words x;
        uniform(x, 4, 4);
        batch(x, true, true);
        assert(refused(x) == (0x10000 | 0x2C1));
        Words y;
        uniform(y, 0, 1);
        assert(refused(y) == (0x10000 | 0x2C1));
        Words z;
        uniform(z, kTint, 1, false);
        assert(refused(z) == (0x10000 | 0x2C0));
        // Two registers from the tint: the second word group lands on kTint + 1.
        Words t;
        uniform(t, kTint, 2);
        assert(refused(t) == (0x10000 | 0x2C1));
        // An incremental write that starts at the config register.
        Words u;
        const uint32_t inc[5] = {0x80000000u | kTint, 1, 2, 3, 4};
        add(u, 0x2C0, inc, 5, true);
        batch(u, true, true);
        assert(refused(u) == 0);
    }

    // State missing before the first draw: a span recorded without the forced state.
    {
        Words x;
        batch(x, true, false);
        assert(refused(x) == (0x20000 | 0x040));
        Words y;
        batch(y, false, true); // untextured first batch
        assert(refused(y, true) == (0x20000 | 0x085));
        assert(refused(y, false) == 0);
    }

    // Morph spans: drawMorph flushes its buffers before the copy, so the span has none, and
    // one that carries attribute buffers (stale addresses next frame) is refused.
    {
        Words m;
        batch(m, true, true, false);
        batch(m, true, false);
        assert(refused(m, true, false) == 0);
        assert(refused(m) == (0x20000 | 0x200));
        Words b;
        batch(b, true, true);
        assert(refused(b) == 0);
        assert(refused(b, true, false) == 0x200);
    }

    std::puts("cmd_span: all checks passed");
    return 0;
}
