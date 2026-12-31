#pragma once
struct C3D_FVec { float x, y, z, w; };
struct C3D_Mtx { C3D_FVec r[4]; };
inline C3D_FVec FVec3_New(float x, float y, float z) { return {x,y,z,0}; }
inline void Mtx_Identity(C3D_Mtx*) {}
inline void Mtx_Translate(C3D_Mtx*, float, float, float, bool) {}
inline void Mtx_RotateY(C3D_Mtx*, float, bool) {}
inline void Mtx_RotateZ(C3D_Mtx*, float, bool) {}
inline void Mtx_RotateX(C3D_Mtx*, float, bool) {}
inline void Mtx_Scale(C3D_Mtx*, float, float, float) {}
inline C3D_FVec FVec4_New(float x, float y, float z, float w) { return {x,y,z,w}; }
inline void Mtx_Multiply(C3D_Mtx*, C3D_Mtx*, C3D_Mtx*) {}
