#pragma once
#include <3ds.h>
#include <string>

using u64 = uint64_t;
inline u64 osGetTime() { return 0; }
struct C2D_Image;
struct C2D_Text { std::string str; };
using C2D_Font = void*;
constexpr u32 C2D_Color32(u8 r, u8 g, u8 b, u8 a) { return u32(r) | u32(g) << 8 | u32(b) << 16 | u32(a) << 24; }
using C2D_TextBuf = int*;
constexpr int C2D_WithColor = 1, C2D_WordWrap = 2, C2D_AlignLeft = 0;
inline C2D_TextBuf C2D_TextBufNew(size_t) { return new int; }
inline void C2D_TextBufDelete(C2D_TextBuf buf) { delete buf; }
inline size_t C2D_TextBufGetNumGlyphs(C2D_TextBuf) { return 0; }
inline void C2D_TextBufClear(C2D_TextBuf) {}
inline void C2D_TextOptimize(C2D_Text*) {}
inline const char* C2D_TextFontParse(C2D_Text* t, C2D_Font, C2D_TextBuf, const char* s) { t->str = s; return s + t->str.size(); }
inline void C2D_TextGetDimensions(const C2D_Text* t, float sx, float sy, float* w, float* h) {
    if (w) *w = 16 * sx * t->str.size();
    if (h) *h = 30 * sy;
}
inline void C2D_DrawTriangle(...) {}
void C2D_DrawText(const C2D_Text*, int, float, float, float, float, float, u32, float = 0);
