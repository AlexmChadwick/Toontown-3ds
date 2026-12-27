// Only the drawing surface is stubbed. ChatMenu still builds, scrolls and selects real rows.
#pragma once

#include <cassert>
#include <cstring>
#include <3ds.h>

struct TextBuffer {
    size_t capacity, used;
};
using C2D_TextBuf = TextBuffer*;
using C2D_Font = void*;
struct C2D_Text {
    size_t length = 0;
};
constexpr int C2D_WithColor = 1, C2D_WordWrap = 2;
inline u32 C2D_Color32(u8, u8, u8, u8) { return 0; }
inline C2D_TextBuf C2D_TextBufNew(size_t n) { return new TextBuffer{n, 0}; }
inline void C2D_TextBufDelete(C2D_TextBuf b) { delete b; }
inline void C2D_TextBufClear(C2D_TextBuf b) { b->used = 0; }
inline const char* C2D_TextFontParse(C2D_Text* t, C2D_Font, C2D_TextBuf b, const char* s) {
    t->length = strlen(s);
    for (const char* p = s; *p; ++p)
        if (*p != ' ') ++b->used;
    assert(b->used <= b->capacity);
    return s + t->length;
}
inline void C2D_TextOptimize(C2D_Text*) {}
inline void C2D_TextGetDimensions(const C2D_Text* t, float sx, float sy, float* w, float* h) {
    *w = sx * t->length * 15;
    *h = sy * 30;
}
inline void C2D_DrawText(const C2D_Text* t, int, float, float, float, float, float, u32, float = 0) {
    assert(t->length);
}
inline void C2D_DrawTriangle(float, float, u32, float, float, u32, float, float, u32, float) {}
