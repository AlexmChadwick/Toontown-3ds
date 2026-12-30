// Extra libctru and citro3d declarations needed by the real RemoteToons headers.
#pragma once
#include <citro3d.h>
using s8=int8_t;
using s16=int16_t;
struct circlePosition { s16 dx,dy; };
struct C3D_RenderTarget;
struct DVLB_s;
struct shaderProgram_s {};
struct C3D_FogLut {};
inline void Mtx_Identity(C3D_Mtx*) {}
// Record the submitted placement without requiring the GPU.
inline float submittedAt[3];
inline float submittedHeading;
inline void Mtx_Translate(C3D_Mtx*,float x,float y,float z,bool) { submittedAt[0]=x;submittedAt[1]=y;submittedAt[2]=z; }
inline void Mtx_RotateZ(C3D_Mtx*,float radians,bool) { submittedHeading=radians; }
