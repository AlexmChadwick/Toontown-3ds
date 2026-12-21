// Only matrix drawing and loader types are unavailable in the host player test.
#pragma once
#include <citro3d.h>
struct LightLock {};
struct LightEvent {};
using Thread = void*;
inline void Mtx_Translate(C3D_Mtx*, float, float, float, bool) {}
inline void Mtx_RotateZ(C3D_Mtx*, float, bool) {}
