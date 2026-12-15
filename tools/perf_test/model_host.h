#pragma once
// Stand-in for the GPU and linear heap in host Model staging tests.
#include <citro3d.h>

using s16 = int16_t;
using GPU_TEXCOLOR = int;
using GPU_TEXTURE_WRAP_PARAM = int;
constexpr int GPU_ETC1 = 12, GPU_REPEAT = 2, GPU_LINEAR = 1, GPU_TEX_2D = 0;
struct C3D_TexInitParams { int width, height, maxLevel, format, type; bool onVram; };
bool C3D_TexInitWithParams(C3D_Tex*, void*, C3D_TexInitParams) { return false; }
void C3D_TexDelete(C3D_Tex*) {}
void C3D_TexFlush(C3D_Tex*) {}
void C3D_TexSetFilter(C3D_Tex*, int, int) {}
void C3D_TexSetFilterMipmap(C3D_Tex*, int) {}
void C3D_TexSetWrap(C3D_Tex*, int, int) {}
void* linearAlloc(size_t n) { return malloc(n); }
void linearFree(void* ptr) { free(ptr); }

#include "render/model.cpp"
void tt::mem::linearLock() {}
void tt::mem::linearUnlock() {}
void tt::log::write(const char*, ...) {}
