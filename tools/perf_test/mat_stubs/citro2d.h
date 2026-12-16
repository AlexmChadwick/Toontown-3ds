#pragma once
#include <cassert>
#include <cstdint>

struct C3D_Tex {};
struct Tex3DS_SubTexture {
    uint16_t w, h;
    float u0, v0, u1, v1;
};
struct C2D_Image { C3D_Tex* tex; const Tex3DS_SubTexture* sub; };
inline void C2D_DrawImageAt(C2D_Image im, float, float, float, void*, float, float) {
    assert(im.tex && im.sub);
}
inline void C2D_DrawImageAtRotated(C2D_Image im, float, float, float, float, void*, float, float) {
    assert(im.tex && im.sub);
}
