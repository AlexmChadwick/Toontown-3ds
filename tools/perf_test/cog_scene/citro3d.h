#pragma once
// The recording citro3d stub plus what a picture needs: real matrices,
// textures with storage, and the depth and cull state of every draw.
#define TT_RASTER
#include <3ds.h>
#include <cmath>
#include <cstdlib>
#include <initializer_list>
struct C3D_Tex { void* data; u32 size, maxLevel; int fmt; };
#include "../renderer/citro3d.h"

using GPU_TEXCOLOR = int;
using GPU_TEXTURE_WRAP_PARAM = int;
constexpr int GPU_ETC1 = 12, GPU_REPEAT = 2, GPU_LINEAR = 1, GPU_TEX_2D = 0;
struct C3D_TexInitParams { int width, height, maxLevel, format, type; bool onVram; };

inline u32 C3D_TexCalcTotalSize(u32 size, u32 maxLevel) {
    u32 total = 0;
    for (u32 i = 0; i <= maxLevel; ++i) total += size >> (2 * i);
    return total;
}
inline bool C3D_TexInitWithParams(C3D_Tex* t, void*, C3D_TexInitParams p) {
    constexpr int bits[] = {32, 24, 16, 16, 16, 16, 16, 8, 8, 8, 4, 4, 4, 8};
    *t = {};
    t->size = u32(p.width * p.height * bits[p.format] / 8);
    t->maxLevel = u32(p.maxLevel);
    t->fmt = p.format;
    t->data = std::malloc(C3D_TexCalcTotalSize(t->size, t->maxLevel));
    return t->data != nullptr;
}
inline void C3D_TexDelete(C3D_Tex* t) { std::free(t->data); }
inline void C3D_TexFlush(C3D_Tex*) {}
inline void C3D_TexSetFilter(C3D_Tex*, int, int) {}
inline void C3D_TexSetFilterMipmap(C3D_Tex*, int) {}
inline void C3D_TexSetWrap(C3D_Tex*, int, int) {}
inline unsigned frameSyncs;
inline void C3D_FrameSync() { ++frameSyncs; }

inline float C3D_AngleFromDegrees(float d) { return d * 3.14159265f / 180; }

// citro3d: right-handed, near at clip z = -w, far at 0, x/y turned for the
// sideways screen.
inline double lensWide, lensHigh; // half extents of the picture at distance 1
inline void Mtx_PerspTilt(C3D_Mtx* m, float fov, float aspect, float n, float f, bool) {
    const float t = std::tan(fov * 0.5f);
    lensWide = t * aspect;
    lensHigh = t;
    *m = {};
    m->r[0].y = 1 / t;
    m->r[1].x = -1 / (t * aspect);
    m->r[2].z = n / (n - f);
    m->r[2].w = f * n / (n - f);
    m->r[3].z = -1;
}
inline void Mtx_LookAt(C3D_Mtx* m, C3D_FVec eye, C3D_FVec at, C3D_FVec up, bool) {
    auto unit = [](C3D_FVec v) {
        const float l = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
        return FVec3_New(v.x / l, v.y / l, v.z / l);
    };
    auto cross = [](C3D_FVec a, C3D_FVec b) {
        return FVec3_New(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
    };
    const auto z = unit(FVec3_New(eye.x - at.x, eye.y - at.y, eye.z - at.z));
    const auto x = unit(cross(up, z));
    const auto y = cross(z, x);
    Mtx_Identity(m);
    int row = 0;
    for (const auto& a : {x, y, z}) {
        m->r[row].x = a.x;
        m->r[row].y = a.y;
        m->r[row].z = a.z;
        m->r[row++].w = -(a.x * eye.x + a.y * eye.y + a.z * eye.z);
    }
}
inline void Mtx_Translate(C3D_Mtx* m, float x, float y, float z, bool right) {
    assert(right);
    for (auto& r : m->r) r.w += r.x * x + r.y * y + r.z * z;
}
inline void Mtx_RotateZ(C3D_Mtx* m, float a, bool right) {
    assert(right);
    const float c = std::cos(a), s = std::sin(a);
    for (auto& r : m->r) {
        const float x = r.x, y = r.y;
        r.x = x * c + y * s;
        r.y = y * c - x * s;
    }
}

enum { kLocBlend = 1, kLocTint, kLocProjection, kLocModelView, kLocUvShift };
inline int shaderInstanceGetUniformLocation(int, const char* name) {
    if (!std::strcmp(name, "projection")) return kLocProjection;
    if (!std::strcmp(name, "modelView")) return kLocModelView;
    if (!std::strcmp(name, "tint")) return kLocTint;
    return std::strcmp(name, "blend") ? kLocUvShift : kLocBlend;
}
inline C3D_Mtx gpuProjection;
inline bool gpuHasProjection; // false with the combined shaders
inline unsigned matrixUploads;
inline void C3D_FVUnifMtx4x4(int, int loc, const C3D_Mtx* m) {
    if (loc == kLocProjection) {
        gpuProjection = *m;
        gpuHasProjection = true;
    } else {
        assert(loc == kLocModelView);
        uploadedMatrix = *m;
        ++matrixUploads;
    }
}
struct GpuDepth { bool test; int func, mask; float scale, offset; int cull; };
inline GpuDepth gpuDepth;
inline void C3D_DepthMap(bool, float scale, float offset) { gpuDepth.scale = scale; gpuDepth.offset = offset; }
inline void C3D_DepthTest(bool on, int func, int mask) { gpuDepth.test = on; gpuDepth.func = func; gpuDepth.mask = mask; }
inline void C3D_CullFace(int mode) { gpuDepth.cull = mode; }
void clearPicture();
inline void C3D_FrameDrawOn(C3D_RenderTarget*) {
    gpuHasProjection = false;
    clearPicture();
}
