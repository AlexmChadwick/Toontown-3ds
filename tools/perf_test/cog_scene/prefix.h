#pragma once
// Declarations the Cog sources use beyond the shared host stubs. Text drawing
// is stripped at link time.
#include <citro3d.h>
#include <citro2d.h>
u64 osGetTime();
struct circlePosition { s16 dx, dy; };
constexpr unsigned KEY_B = 1u << 1;
void C2D_TextBufDelete(C2D_TextBuf);
C2D_TextBuf C2D_TextBufNew(unsigned);
void C2D_TextGetDimensions(const C2D_Text*, float, float, float*, float*);
constexpr int C2D_WithColor = 1;
u32 C2D_Color32f(float, float, float, float);
void C2D_DrawText(const C2D_Text*, int, float, float, float, float, float, u32);
