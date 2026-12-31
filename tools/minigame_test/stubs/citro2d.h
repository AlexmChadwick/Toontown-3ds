#pragma once
struct C3D_RenderTarget {};
struct C2D_Text {};
using C2D_TextBuf = void*;
using C2D_Font = void*;
constexpr int C2D_WithColor = 1, C2D_AlignCenter = 2, C2D_WordWrap = 4;
inline C2D_TextBuf C2D_TextBufNew(int) { return nullptr; }
inline void C2D_TextBufClear(C2D_TextBuf) {}
inline void C2D_TextBufDelete(C2D_TextBuf) {}
inline void C2D_TextOptimize(C2D_Text*) {}
inline const char* C2D_TextFontParse(C2D_Text*, C2D_Font, C2D_TextBuf, const char* text) { return text; }
inline unsigned C2D_Color32f(float, float, float, float) { return 0; }
inline void C2D_DrawText(const C2D_Text*, int, float, float, float, float, float, ...) {}
