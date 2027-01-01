// What photo_game.cpp and zone_actors.cpp need beyond the recorder's citro3d.h. Nothing is drawn.
#pragma once
#include <citro3d.h>
struct circlePosition { s16 dx = 0, dy = 0; };
enum : u32 { KEY_A = 1, KEY_DRIGHT = 1 << 4, KEY_DLEFT = 1 << 5, KEY_DUP = 1 << 6, KEY_DDOWN = 1 << 7,
             KEY_R = 1 << 8, KEY_L = 1 << 9 };
inline void Mtx_Translate(C3D_Mtx*, float, float, float, bool) {}
inline void Mtx_RotateZ(C3D_Mtx*, float, bool) {}
inline void Mtx_Scale(C3D_Mtx*, float, float, float) {}
