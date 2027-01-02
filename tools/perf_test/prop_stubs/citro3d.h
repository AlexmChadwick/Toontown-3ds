#pragma once
#include <3ds.h>

struct C3D_FVec { float x, y, z, w; };
struct C3D_Mtx { C3D_FVec r[4]; };
inline void Mtx_Identity(C3D_Mtx* m) {
    *m = {};
    m->r[0].x = m->r[1].y = m->r[2].z = m->r[3].w = 1;
}
inline C3D_FVec FVec4_New(float x, float y, float z, float w) { return {x, y, z, w}; }
inline C3D_FVec Mtx_MultiplyFVec4(const C3D_Mtx* m, C3D_FVec v) {
    auto dot = [v](C3D_FVec row) { return row.x * v.x + row.y * v.y + row.z * v.z + row.w * v.w; };
    return {dot(m->r[0]), dot(m->r[1]), dot(m->r[2]), dot(m->r[3])};
}
