// Reuse the host Player and Citro stubs. No graphics or sound device required.
#pragma once
#include <citro3d.h>
#include <citro2d.h>

using s8 = int8_t;
using s16 = int16_t;
struct circlePosition { s16 dx, dy; };
struct C3D_RenderTarget;
struct DVLB_s;
struct shaderProgram_s {};
struct C3D_FogLut {};
constexpr u32 KEY_A = 1, KEY_B = 2, KEY_L = 4, KEY_R = 8;
inline C3D_FVec FVec3_New(float x, float y, float z) { return {x, y, z, 0}; }
inline void Mtx_Identity(C3D_Mtx* m) { *m = {}; }
inline void Mtx_Translate(C3D_Mtx* m, float x, float y, float z, bool) {
    m->r[0].w += x;
    m->r[1].w += y;
    m->r[2].w += z;
}
inline void Mtx_RotateZ(C3D_Mtx*, float, bool) {}
constexpr u32 KEY_DLEFT = 16, KEY_DRIGHT = 32, KEY_TOUCH = 64;
struct touchPosition { u16 px, py; };
inline void Mtx_RotateX(C3D_Mtx*, float, bool) {}
inline void Mtx_Multiply(C3D_Mtx*, const C3D_Mtx*, const C3D_Mtx*) {}
inline void Mtx_Scale(C3D_Mtx*, float, float, float) {}

struct C2D_ImageTint {};
struct Tex3DS_SubTexture { u16 w, h; float left, top, right, bottom; };
struct C2D_Image { C3D_Tex* tex; const Tex3DS_SubTexture* sub; };
constexpr int C2D_WithColor = 1, C2D_TintMult = 2, C2D_TintSolid = 3;
inline u32 C2D_Color32(int, int, int, int) { return 0; }
inline u32 C2D_Color32f(float, float, float, float) { return 0; }
inline C2D_TextBuf C2D_TextBufNew(size_t) { return new FakeTextBuffer; }
inline void C2D_TextBufDelete(C2D_TextBuf b) { delete b; }
inline void C2D_TextBufClear(C2D_TextBuf) {}
inline const char* C2D_TextFontParse(C2D_Text*, C2D_Font, C2D_TextBuf, const char* s) { return s; }
inline void C2D_TextOptimize(C2D_Text*) {}
inline void C2D_TextGetDimensions(C2D_Text*, float, float, float*, float*) {}
inline void C2D_DrawText(C2D_Text*, int, float, float, float, float, float, u32) {}
inline void C2D_DrawRectSolid(float, float, float, float, float, u32) {}
inline void C2D_SetTintMode(int) {}
inline void C2D_PlainImageTint(C2D_ImageTint*, u32, float) {}
inline void C2D_DrawImageAt(C2D_Image, float, float, float, const C2D_ImageTint*, float, float) {}
inline void C2D_DrawImageAtRotated(C2D_Image, float, float, float, float, const C2D_ImageTint*, float, float) {}
