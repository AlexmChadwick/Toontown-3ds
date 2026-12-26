#pragma once
// Record the draw state under test. No hardware timing or rasterization.
#include <3ds.h>
#include <cstring>
#include <cassert>
using s16 = int16_t;
enum {
    GFX_BOTTOM, GFX_LEFT, GFX_RIGHT, GFX_TOP, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8, GPU_SHORT,
    GPU_UNSIGNED_BYTE, GPU_VERTEX_SHADER, C3D_CLEAR_ALL, GPU_FOG, GPU_NO_FOG, GPU_PLAIN_DENSITY,
    GPU_GREATER, GPU_ALWAYS, GPU_WRITE_ALL, GPU_WRITE_COLOR, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO,
    GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_CULL_NONE, GPU_CULL_BACK_CCW, C3D_RGB, C3D_Alpha,
    C3D_Both, GPU_PRIMARY_COLOR, GPU_TEXTURE0, GPU_MODULATE, GPU_REPLACE, GPU_TRIANGLES, C3D_UNSIGNED_SHORT
};
constexpr int GPU_A8 = 8;
using GPU_CULLMODE = int;
constexpr float C3D_AspectRatioTop = 1;
#define GX_TRANSFER_FLIP_VERT(x) 0
#define GX_TRANSFER_OUT_TILED(x) 0
#define GX_TRANSFER_RAW_COPY(x) 0
#define GX_TRANSFER_IN_FORMAT(x) 0
#define GX_TRANSFER_OUT_FORMAT(x) 0
#define GX_TRANSFER_SCALING(x) 0
struct C3D_FVec {
    union { struct { float w, z, y, x; }; float c[4]; };
};
union C3D_Mtx { C3D_FVec r[4]; float m[16]; };
struct C3D_Tex { int fmt; void* data = nullptr; u32 size = 0, maxLevel = 0; };
inline u32 C3D_TexCalcTotalSize(u32 size, u32) { return size; }
struct C3D_TexEnv { int rgb, alpha, rgbOp, alphaOp; };
struct C3D_RenderTarget {};
struct C3D_FogLut {};
struct C3D_AttrInfo { int count; };
struct C3D_BufInfo { const void* data[3]; unsigned count; };
struct DVLB_s { int DVLE[1]; };
struct shaderProgram_s { int vertexShader; };
inline C3D_FVec FVec4_New(float x, float y, float z, float w) {
    C3D_FVec v{};
    v.x = x; v.y = y; v.z = z; v.w = w;
    return v;
}
inline C3D_FVec FVec3_New(float x, float y, float z) { return FVec4_New(x, y, z, 1); }
inline C3D_FVec FVec4_Add(C3D_FVec a, C3D_FVec b) {
    return FVec4_New(a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w);
}
inline C3D_FVec FVec4_Negate(C3D_FVec a) { return FVec4_New(-a.x, -a.y, -a.z, -a.w); }
inline C3D_FVec FVec4_Subtract(C3D_FVec a, C3D_FVec b) { return FVec4_Add(a, FVec4_Negate(b)); }
inline void Mtx_Identity(C3D_Mtx* m) {
    *m = {};
    m->r[0].x = m->r[1].y = m->r[2].z = m->r[3].w = 1;
}
inline C3D_Mtx testView{}, testProjection{}, uploadedMatrix{};
inline unsigned matrixProducts, vectorProducts;
inline C3D_FVec Mtx_MultiplyFVec4(const C3D_Mtx* m, C3D_FVec v) {
    ++vectorProducts;
    C3D_FVec out{};
    for (int i = 0; i < 4; ++i) {
        const auto& a = m->r[i];
        out.c[3 - i] = a.x * v.x + a.y * v.y + a.z * v.z + a.w * v.w;
    }
    return out;
}
// citro3d accumulates x, y, z, w in order. The ARM11 VFP multiply-add
// rounds the product separately, so host builds disable FP contraction.
inline void Mtx_Multiply(C3D_Mtx* m, const C3D_Mtx* a, const C3D_Mtx* b) {
    ++matrixProducts;
    for (int i = 0; i < 4; ++i) for (int j = 0; j < 4; ++j)
        m->r[i].c[j] = a->r[i].x * b->r[0].c[j] + a->r[i].y * b->r[1].c[j] +
                       a->r[i].z * b->r[2].c[j] + a->r[i].w * b->r[3].c[j];
}
inline void Mtx_PerspTilt(C3D_Mtx* m, ...) { *m = testProjection; }
inline void Mtx_PerspStereoTilt(C3D_Mtx* m, ...) { *m = testProjection; }
inline void Mtx_LookAt(C3D_Mtx* m, ...) { *m = testView; }
inline void C3D_FVUnifMtx4x4(int, int, const C3D_Mtx* m) { uploadedMatrix = *m; }
inline u32 commandWords = 768 * 1024 / 4, usedWords, wordsPerDraw;
inline void GPUCMD_GetBuffer(u32**, u32* size, u32* offset) {
    *size = commandWords;
    *offset = usedWords;
}
inline float C3D_AngleFromDegrees(float d) { return d; }
inline float FogLut_CalcZ(...) { return 1; }
inline DVLB_s* DVLB_ParseFile(...) { static DVLB_s d{}; return &d; }
inline int shaderInstanceGetUniformLocation(int, const char* name) {
    if (!std::strcmp(name, "tint")) return 2;
    return !std::strcmp(name, "blend");
}
inline C3D_RenderTarget* C3D_RenderTargetCreate(...) { static C3D_RenderTarget t; return &t; }
inline int activeAttributes, builtAttributes;
inline void C3D_SetAttrInfo(C3D_AttrInfo* layout) { activeAttributes = layout->count; }
inline void AttrInfo_Init(C3D_AttrInfo* layout) { layout->count = 0; }
inline void AttrInfo_AddLoader(C3D_AttrInfo* layout, int reg, int fmt, int count) {
    assert(reg == layout->count && reg < 5 && count == (reg == 1 ? 2 : 4));
    assert(fmt == (reg == 2 ? GPU_UNSIGNED_BYTE : GPU_SHORT));
    ++layout->count;
    ++builtAttributes;
}
inline C3D_BufInfo activeBuffers{};
inline unsigned bufferAdds, bufferRestores;
inline C3D_BufInfo* C3D_GetBufInfo() { return &activeBuffers; }
inline void C3D_SetBufInfo(C3D_BufInfo* src) {
    activeBuffers = *src;
    ++bufferRestores;
}
inline void BufInfo_Init(C3D_BufInfo* buf) { *buf = {}; }
inline int BufInfo_Add(C3D_BufInfo* buf, const void* data, u32 stride, int attributes, unsigned permutation) {
    const auto i = buf->count++;
    assert(i < 3 && stride == (i ? 8u : 16u) && attributes == (i ? 1 : 3));
    assert(permutation == (i ? i + 2 : 0x210u));
    buf->data[i] = data;
    ++bufferAdds;
    return i;
}
#define STUB(name) inline void name(...) {}
inline u32 clearColor, fogColor;
inline int fogMode;
inline void C3D_RenderTargetClear(C3D_RenderTarget*, int, u32 color, u32) { clearColor = color; }
inline void C3D_FogGasMode(int mode, int, bool) { fogMode = mode; }
inline void C3D_FogColor(u32 color) { fogColor = color; }
STUB(C3D_RenderTargetDelete) STUB(C3D_RenderTargetSetOutput) STUB(C3D_FrameDrawOn)
STUB(C3D_BindProgram) STUB(shaderProgramFree) STUB(DVLB_Free)
inline int shaderProgramInit(shaderProgram_s*) { return 0; }
inline int shaderProgramSetVsh(shaderProgram_s* p, ...) { p->vertexShader = 1; return 0; }
STUB(C3D_FogLutBind) STUB(FogLut_FromArray)
inline float depthBias;
inline void C3D_DepthMap(bool, float, float offset) { depthBias = offset; }
STUB(C3D_DepthTest) STUB(C3D_AlphaTest) STUB(C3D_AlphaBlend)
inline GPU_CULLMODE activeCull;
inline void C3D_CullFace(GPU_CULLMODE mode) { activeCull = mode; }
#undef STUB
inline C3D_TexEnv env{};
inline C3D_Tex* bound;
inline unsigned envWrites, blendWrites;
inline float blend;
inline C3D_TexEnv* C3D_GetTexEnv(int) { ++envWrites; return &env; }
inline void C3D_TexBind(int, C3D_Tex* tex) { bound = tex; }
inline void C3D_TexEnvInit(C3D_TexEnv* p) { *p = {}; }
inline void C3D_TexEnvSrc(C3D_TexEnv* p, int mask, int src, int, int) {
    if (mask != C3D_Alpha) p->rgb = src;
    if (mask != C3D_RGB) p->alpha = src;
}
inline void C3D_TexEnvFunc(C3D_TexEnv* p, int mask, int op) {
    if (mask != C3D_Alpha) p->rgbOp = op;
    if (mask != C3D_RGB) p->alphaOp = op;
}
inline float lastTint[4];
inline unsigned tintWrites;
inline void C3D_FVUnifSet(int, int loc, float v, float g, float b, float a) {
    if (loc == 1) { ++blendWrites; blend = v; }
    if (loc == 2) {
        ++tintWrites;
        lastTint[0] = v; lastTint[1] = g; lastTint[2] = b; lastTint[3] = a;
    }
}
void C3D_DrawElements(int, u32 count, int, const u16* indices);
void C3D_DrawArrays(int, int, u32 count);
