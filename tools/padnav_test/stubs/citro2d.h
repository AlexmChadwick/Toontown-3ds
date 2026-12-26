#pragma once
#include <cstddef>
#include <string>

using C2D_Font = void*;
using C2D_TextBuf = size_t*;
struct C2D_Text {
    std::string value;
};
enum { C2D_AlignLeft = 0, C2D_WithColor = 1, C2D_WordWrap = 2 };
inline C2D_TextBuf C2D_TextBufNew(size_t) { return new size_t(0); }
inline void C2D_TextBufDelete(C2D_TextBuf b) { delete b; }
inline size_t C2D_TextBufGetNumGlyphs(C2D_TextBuf b) { return *b; }
inline void C2D_TextBufClear(C2D_TextBuf b) { *b = 0; }
inline const char* C2D_TextFontParse(C2D_Text* t, C2D_Font, C2D_TextBuf b, const char* s) {
    t->value = s;
    *b += t->value.size();
    return s + t->value.size();
}
inline void C2D_TextOptimize(C2D_Text*) {}
inline void C2D_TextGetDimensions(const C2D_Text* t, float sx, float sy, float* w, float* h) {
    *w = t->value.size() * 16 * sx;
    *h = 24 * sy;
}
void C2D_DrawText(const C2D_Text*, int, float, float, float, float, float, ...);
inline void C2D_DrawTriangle(...) {}
