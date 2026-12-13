// Per-model command spans (static zone chunks).
//
// citro3d spends about 2k instructions on every C3D_DrawElements (a context walk, a 96-entry
// dirty uniform scan and some 14 GPUCMD_Add calls), so a zone frame of ~130 draws is most of
// the world pass on the CPU. A chunk's batch commands do not change between frames: the same
// textures, texenv, depth / alpha / cull state, tint and index ranges. Renderer records the
// words citro3d emits for one chunk (after flushing the model-view upload, with every batch
// state forced, so the span does not depend on what was bound before it) and copies them on
// later frames instead of walking the batches again.
//
// checkModelSpan decides whether a recorded span may be copied anywhere in a world pass:
// only registers from a fixed allowlist (draw state and draw triggers), uniform data only
// into the tint register, and the state every copy relies on written before the first draw.
//
// Pure word parsing, no libctru: host tested by tools/perf_test/cmd_span.cpp.
#pragma once

#include <cstdint>

namespace tt::render {

struct SpanCheck {
    uint32_t draws = 0;      // DRAWELEMENTS triggers
    uint32_t refusedReg = 0; // 0: accepted; 0xFFFF malformed; 0x1xxxx a uniform outside the tint
                             // register; 0x2xxxx a required register missing before the first
                             // draw (low bits: the register); otherwise the register refused
};

// `tintReg` is the vertex shader float uniform register of the tint (32-bit uploads only).
// `needTexture` requires the texture unit 0 address before the first draw (the first drawn
// batch is textured). Returns true when the span is self-contained and safe to copy.
// `needBuffers` requires the attribute buffer location before the first draw; morph spans pass
// false, since drawMorph flushes its per-frame buffers before every copy; such a span is refused
// if it writes any attribute buffer register (0x200 to 0x226).
bool checkModelSpan(const uint32_t* words, uint32_t count, uint32_t tintReg, bool needTexture, SpanCheck* out,
                    bool needBuffers = true);

} // namespace tt::render
