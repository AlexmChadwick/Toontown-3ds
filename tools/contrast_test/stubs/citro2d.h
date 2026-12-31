#pragma once

#include "3ds.h"
#include "citro3d.h"
#include <cstddef>

enum {
    C2D_WithColor = 1u << 0,
    C2D_AlignLeft = 1u << 1,
    C2D_AlignRight = 1u << 2,
    C2D_AlignCenter = 1u << 3,
    C2D_WordWrap = 1u << 4,
};

struct C2D_TextBuf_s {
    size_t glyphs = 0;
};
using C2D_TextBuf = C2D_TextBuf_s*;

struct C2D_Text {
    char str[128] = {};
};

using C2D_Font = void*;
struct C2D_Image {
    void* tex = nullptr;
    const void* sub = nullptr;
};

inline u32 C2D_Color32(u8 r, u8 g, u8 b, u8 a) {
    return u32(r) | u32(g) << 8 | u32(b) << 16 | u32(a) << 24;
}

C2D_TextBuf C2D_TextBufNew(size_t glyphs);
void C2D_TextBufDelete(C2D_TextBuf buf);
void C2D_TextBufClear(C2D_TextBuf buf);
size_t C2D_TextBufGetNumGlyphs(C2D_TextBuf buf);
const char* C2D_TextFontParse(C2D_Text* text, C2D_Font font, C2D_TextBuf buf, const char* str);
void C2D_TextOptimize(C2D_Text* text);
void C2D_TextGetDimensions(const C2D_Text* text, float scaleX, float scaleY, float* width, float* height);
void C2D_DrawText(const C2D_Text* text, u32 flags, float x, float y, float z, float scaleX, float scaleY,
                  u32 color, ...);
void C2D_DrawRectSolid(float x, float y, float z, float w, float h, u32 color);
void C2D_DrawRectangle(float x, float y, float z, float w, float h, u32 c0, u32 c1, u32 c2, u32 c3);
void C2D_DrawTriangle(float x0, float y0, u32 c0, float x1, float y1, u32 c1, float x2, float y2, u32 c2,
                      float z);
void C2D_Flush();
