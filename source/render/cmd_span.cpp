#include "render/cmd_span.h"

namespace tt::render {

namespace {

// PICA register ids (libctru gpu/registers.h), spelled out so the host test needs no libctru.
constexpr uint32_t kRegCull = 0x0040;          // FACECULLING_CONFIG
constexpr uint32_t kRegDepthScale = 0x004D;    // DEPTHMAP_SCALE (layer bias)
constexpr uint32_t kRegTex0Addr = 0x0085;      // TEXUNIT0_ADDR1
constexpr uint32_t kRegTexEnv0 = 0x00C0;       // TEXENV0_SOURCE
constexpr uint32_t kRegAlphaTest = 0x0104;     // FRAGOP_ALPHA_TEST
constexpr uint32_t kRegDepthMask = 0x0107;     // DEPTH_COLOR_MASK
constexpr uint32_t kRegAttribLoc = 0x0200;     // ATTRIBBUFFERS_LOC
constexpr uint32_t kRegAttribLast = 0x0226;    // ATTRIBBUFFERB_CONFIG2 (the last buffer word)
constexpr uint32_t kRegDrawElements = 0x022F;  // DRAWELEMENTS
constexpr uint32_t kRegUniformConfig = 0x02C0; // VSH_FLOATUNIFORM_CONFIG
constexpr uint32_t kRegUniformDataFirst = 0x02C1;
constexpr uint32_t kRegUniformDataLast = 0x02C8;

struct Range {
    uint32_t lo, hi;
};
// What a zone chunk's batches make citro3d write: texture unit 0 and the unit config,
// texenv stage 0, the fragment operation group (C3Di_EffectBind in citro3d 1.7.1 writes 0x040,
// 0x04D-0x04E, 0x061-0x062, 0x06A, 0x06D, 0x100-0x104, 0x107, 0x118, 0x126 and 0x130), the
// attribute and index buffers, the draw sequence of C3D_DrawElements and the uniform window.
// Not here, so refused: framebuffer, command list, fog / gas LUTs, shader code and the other
// texture units and texenv stages.
constexpr Range kAllowed[] = {
    {0x0040, 0x0040}, {0x004D, 0x004E}, {0x0061, 0x0062}, {0x006A, 0x006A}, {0x006D, 0x006D},
    {0x0080, 0x008E}, {0x00C0, 0x00C4}, {0x0100, 0x0107}, {0x0118, 0x0118}, {0x0126, 0x0126},
    {0x0130, 0x0130}, {0x0200, 0x022A}, {0x022F, 0x022F}, {0x0231, 0x0231}, {0x0245, 0x0245},
    {0x0253, 0x0253}, {0x025E, 0x025F}, {0x02C0, 0x02C8},
};

bool allowed(uint32_t reg) {
    for (const Range& r : kAllowed)
        if (reg >= r.lo && reg <= r.hi) return true;
    return false;
}

constexpr uint32_t kRequired[] = {kRegCull, kRegDepthScale, kRegTexEnv0, kRegAlphaTest, kRegDepthMask,
                                  kRegAttribLoc, kRegUniformDataFirst};

} // namespace

bool checkModelSpan(const uint32_t* words, uint32_t count, uint32_t tintReg, bool needTexture, SpanCheck* out,
                    bool needBuffers) {
    SpanCheck sink;
    SpanCheck& r = out ? *out : sink;
    r = SpanCheck{};
    // Registers written before the first draw (only the ones kRequired names matter).
    bool seenReq[sizeof kRequired / sizeof kRequired[0]] = {};
    bool seenTex = false;
    int uniformReg = -1; // vec4 register the next uniform data word lands in
    uint32_t lane = 0;
    uint32_t i = 0;
    while (i < count) {
        r.refusedReg = 0xFFFF;
        if (count - i < 2) return false;
        const uint32_t header = words[i + 1];
        const uint32_t reg = header & 0xFFFF;
        const uint32_t extra = (header >> 20) & 0xFF;
        const uint32_t mask = (header >> 16) & 0xF;
        const bool incremental = (header >> 31) != 0;
        if ((header >> 28) & 0x7) return false;
        if (reg > 0x3FF) return false;
        const uint32_t total = 2 + extra + (extra & 1);
        if (total > count - i) return false;
        const uint32_t n = extra + 1;
        // Parameter k is words[i] for k = 0, else words[i + 1 + k]; register reg (+ k if incremental).
        for (uint32_t k = 0; k < n; ++k) {
            const uint32_t at = incremental ? reg + k : reg;
            const uint32_t value = k == 0 ? words[i] : words[i + 1 + k];
            // A morph span must not carry the attribute buffers: they move every frame.
            if (at > 0x3FF || !allowed(at) || (!needBuffers && at >= kRegAttribLoc && at <= kRegAttribLast)) {
                r.refusedReg = at;
                return false;
            }
            if (r.draws == 0) {
                for (uint32_t q = 0; q < sizeof kRequired / sizeof kRequired[0]; ++q)
                    if (at == kRequired[q]) seenReq[q] = true;
                if (at == kRegTex0Addr) seenTex = true;
            }
            if (at == kRegUniformConfig) {
                if (mask != 0xF || !(value >> 31)) { // f24 uploads are citro3d's shader constants
                    r.refusedReg = 0x10000 | at;
                    return false;
                }
                uniformReg = static_cast<int>(value & 0x7F);
                lane = 0;
            } else if (at >= kRegUniformDataFirst && at <= kRegUniformDataLast) {
                if (mask != 0xF || uniformReg != static_cast<int>(tintReg)) {
                    r.refusedReg = 0x10000 | at;
                    return false;
                }
                if (++lane == 4) {
                    lane = 0;
                    ++uniformReg;
                }
            } else if (at == kRegDrawElements) {
                if (r.draws == 0) {
                    for (uint32_t q = 0; q < sizeof kRequired / sizeof kRequired[0]; ++q)
                        if (!seenReq[q] && (needBuffers || kRequired[q] != kRegAttribLoc)) {
                            r.refusedReg = 0x20000 | kRequired[q];
                            return false;
                        }
                    if (needTexture && !seenTex) {
                        r.refusedReg = 0x20000 | kRegTex0Addr;
                        return false;
                    }
                }
                ++r.draws;
            }
        }
        i += total;
    }
    r.refusedReg = 0;
    return true;
}

} // namespace tt::render
