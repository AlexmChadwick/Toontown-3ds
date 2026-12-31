#pragma once
#include "render/model.h"

struct C3D_Mtx {};
inline void Mtx_Identity(C3D_Mtx*) {}
inline void Mtx_Translate(C3D_Mtx*, float, float, float, bool) {}
inline void Mtx_RotateZ(C3D_Mtx*, float, bool) {}
namespace tt::render {
struct Renderer { void drawModel(Model&, const C3D_Mtx&) {} };
}
