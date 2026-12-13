// Reuse the host Toon's Citro3D types. Player math, input decoding,
// motion, collision and camera sweeps all come from the production code.
#pragma once
#include "../anim_test/remote_stubs.h"

constexpr u32 KEY_A = 1, KEY_B = 2, KEY_L = 4, KEY_R = 8;
inline C3D_FVec FVec3_New(float x, float y, float z) { return {x, y, z, 0}; }
