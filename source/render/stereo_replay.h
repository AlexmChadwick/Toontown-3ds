// Right-eye replay of the left eye's world commands (stereo only).
//
// Both stereo eyes share the view matrix; Mtx_PerspStereoTilt puts the eye shift in the
// projection (vertex shader float uniforms c0..c3 in world.v.pica and morph.v.pica). The
// left eye's GPU command words, from just after its framebuffer and state flush to the end
// of its pass, are therefore the right eye's commands with only the projection values
// different. Renderer copies that span after the right eye's own flush and rewrites every
// projection upload in the copy with patchStereoReplay instead of walking the scene again.
//
// Pure word parsing, no libctru: host tested by tools/perf_test/stereo_replay.cpp.
#pragma once

#include <cstdint>

namespace tt::render {

// Vertex shader float uniform register of the first projection row (both world shaders).
constexpr uint32_t kReplayProjectionReg = 0;

// Walks PICA command words (GPUCMD_Add layout: first parameter, header, the remaining
// parameters, one pad word when the remaining count is odd) and replaces every 32-bit float
// uniform word written to registers kReplayProjectionReg..+3 with the matching word of
// `projection` (16 words, the raw C3D_FVec rows as citro3d uploads them).
// Returns false, possibly after partial edits, when the span cannot be replayed for the
// other eye: a truncated command, a framebuffer address / size / format or command list
// register, an f24 upload (citro3d's shader constants) over the projection rows, or uniform
// data without a preceding index write. f24 uploads elsewhere are 3 words a register.
// `refusedReg` (optional) receives the register that stopped it (0xFFFF: a malformed command).
bool patchStereoReplay(uint32_t* words, uint32_t count, const uint32_t projection[16],
                       uint32_t* refusedReg = nullptr);

} // namespace tt::render
