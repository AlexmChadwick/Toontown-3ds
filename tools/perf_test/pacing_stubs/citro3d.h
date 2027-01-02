#pragma once
#include <3ds.h>

constexpr unsigned C3D_FRAME_SYNCDRAW = 1;
u32 C3D_FrameCounter(int screen);
bool C3D_FrameBegin(unsigned flags);
void C3D_FrameEnd(unsigned flags);
void C3D_FrameSync();
