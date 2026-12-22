#include "render/renderer.h"

#include "render/actor_matrix.h"
#include "render/near_clip.h"
#include "render/quality.h"
#include "render/stereo.h"
#include "render/batch_visibility.h"

#include <cmath>
#include <cstring>

#include "core/log.h"
#include "core/memory.h"
#include "morph_shbin.h"
#include "world_shbin.h"
#include "world_fast_shbin.h"
#include "morph_fast_shbin.h"

namespace tt::render {

namespace {

constexpr u32 kVertexStride = 16;
constexpr u32 kMorphStride = 8; // tta frame vertex: s16 x, y, z, pad
// Depth bias per "draw in front" layer (eyes over face, pupils over eyes).
// Positive = nearer, because citro3d's perspective + GPU_GREATER is reversed-Z.
constexpr float kLayerDepthBias = 0.00005f;
// C3D_GetCmdBufUsage is a completed-frame statistic. On a sudden increase
// in stereo draws it can still report the previous, much smaller scene.
// Read the current segment in words and leave room for the HUD and frame end.
inline bool hasCommandSpace() {
    constexpr u32 reserve = 80 * 1024 / sizeof(u32);
    u32 size, used;
    GPUCMD_GetBuffer(nullptr, &size, &used);
    return used < size && size - used > reserve;
}
// Frame scratch shared by additive effects and near-plane clipping.
constexpr u32 kScratchBytes = 64 * 1024;

constexpr u32 kDisplayTransferFlags =
    GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) |
    GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8) |
    GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO);

bool identityWorld(const C3D_Mtx& world) {
    // citro3d stores each row in w,z,y,x order. No matrix construction
    // or tolerance here: even a tiny placement needs the full transform.
    static constexpr float identity[16] = {0, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 0};
    return std::memcmp(world.m, identity, sizeof(identity)) == 0;
}

bool inBlendPass(const Batch& b, int pass) {
    return !pass || (b.blend == kBlendAlpha) == (pass == 2);
}

// Multiply basis by a diagonal scale and translation in citro3d's x,y,z,w
// order. Preserve the signs of zeroes as well: the identity translation
// adds +0, and each scaled component normally includes three zero products.
void zoneModelView(C3D_Mtx& out, const C3D_Mtx& basis, const float* scale, const float* offset) {
    const float t[] = {offset[0] + 0.f, offset[1] + 0.f, offset[2] + 0.f};
    dequantizeWorld(out.m, basis.m, scale, t);
    for (int i = 0; i < 4; ++i) {
        const auto& r = basis.r[i];
        const float z = r.x * 0.f + r.y * 0.f + r.z * 0.f + r.w * 0.f;
        out.r[i].x += z;
        out.r[i].y += z;
        out.r[i].z += z;
    }
}

C3D_FVec normalizePlane(C3D_FVec p) {
    const float len = sqrtf(p.x * p.x + p.y * p.y + p.z * p.z);
    return FVec4_New(p.x / len, p.y / len, p.z / len, p.w / len);
}

} // namespace

void Renderer::linkOutputs(C3D_RenderTarget* bottom) {
    C3D_RenderTargetSetOutput(topLeft_, GFX_TOP, GFX_LEFT, kDisplayTransferFlags);
    C3D_RenderTargetSetOutput(topRight_, GFX_TOP, GFX_RIGHT, kDisplayTransferFlags);
    if (bottom) C3D_RenderTargetSetOutput(bottom, GFX_BOTTOM, GFX_LEFT, kDisplayTransferFlags);
}

bool Renderer::init() {
    topLeft_ = C3D_RenderTargetCreate(240, 400, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
    topRight_ = C3D_RenderTargetCreate(240, 400, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
    if (!topLeft_ || !topRight_) {
        TT_LOG("renderer: cannot create render targets");
        return false;
    }
    C3D_RenderTargetSetOutput(topLeft_, GFX_TOP, GFX_LEFT, kDisplayTransferFlags);
    C3D_RenderTargetSetOutput(topRight_, GFX_TOP, GFX_RIGHT, kDisplayTransferFlags);

    {
        mem::LinearGuard g;
        scratch_ = static_cast<u8*>(linearAlloc(kScratchBytes));
    }
    if (!loadProgram(world_shbin, world_shbin_size, &programs_[kModeStatic])) return false;
    if (!loadProgram(morph_shbin, morph_shbin_size, &programs_[kModeMorph])) return false;
    // Static and animated parts alternate frequently in a crowd. The two
    // layouts are immutable and shared by the regular and combined shaders.
    for (int mode = 0; mode < kModeCount; ++mode) {
        auto* attr = &layouts_[mode];
        AttrInfo_Init(attr);
        AttrInfo_AddLoader(attr, 0, GPU_SHORT, 4);         // padded position
        AttrInfo_AddLoader(attr, 1, GPU_SHORT, 2);         // UV
        AttrInfo_AddLoader(attr, 2, GPU_UNSIGNED_BYTE, 4); // RGBA
        if (mode == kModeMorph) {
            AttrInfo_AddLoader(attr, 3, GPU_SHORT, 4);
            AttrInfo_AddLoader(attr, 4, GPU_SHORT, 4);
        }
    }
    if (!baseQuality().new3ds) {
        // Optional. Memory pressure on startup must still leave normal shaders usable.
        loadProgram(world_fast_shbin, world_fast_shbin_size, &programs_[kModeCount + kModeStatic]);
        loadProgram(morph_fast_shbin, morph_fast_shbin_size, &programs_[kModeCount + kModeMorph]);
    }
    return true;
}

bool Renderer::loadProgram(const u8* shbin, u32 size, Program* out) {
    out->dvlb = DVLB_ParseFile(reinterpret_cast<u32*>(const_cast<u8*>(shbin)), size);
    if (!out->dvlb) return false;
    const bool initialized = shaderProgramInit(&out->program) >= 0;
    if (!initialized || shaderProgramSetVsh(&out->program, &out->dvlb->DVLE[0]) < 0 ||
        !out->program.vertexShader) {
        if (initialized) shaderProgramFree(&out->program);
        DVLB_Free(out->dvlb);
        out->dvlb = nullptr;
        return false;
    }
    out->uProjection = shaderInstanceGetUniformLocation(out->program.vertexShader, "projection");
    out->uModelView = shaderInstanceGetUniformLocation(out->program.vertexShader, "modelView");
    out->uTint = shaderInstanceGetUniformLocation(out->program.vertexShader, "tint");
    out->uBlend = shaderInstanceGetUniformLocation(out->program.vertexShader, "blend");
    out->uUvShift = shaderInstanceGetUniformLocation(out->program.vertexShader, "uvShift");
    return true;
}

void Renderer::shutdown() {
    for (Program& p : programs_) {
        if (!p.dvlb) continue;
        shaderProgramFree(&p.program);
        DVLB_Free(p.dvlb);
        p.dvlb = nullptr;
    }
    if (scratch_) {
        mem::LinearGuard g;
        linearFree(scratch_);
        scratch_ = nullptr;
    }
    if (topLeft_) C3D_RenderTargetDelete(topLeft_);
    if (topRight_) C3D_RenderTargetDelete(topRight_);
    topLeft_ = topRight_ = nullptr;
}

void Renderer::bindMode(Mode mode) {
    if (mode == mode_) return;
    mode_ = mode;
    morphBlendValid_ = false;
    batchState_.tintValid = false;
    batchState_.uvShiftValid = false;
    batchState_.geometryValid = false;
    const Program& p = program(mode);
    C3D_BindProgram(const_cast<shaderProgram_s*>(&p.program));
    C3D_SetAttrInfo(&layouts_[mode]);
    if (!combined_) {
        ++stats_.uniformUploads;
        C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, p.uProjection, &projection_);
    }
}

void Renderer::beginWorld(C3D_RenderTarget* target, const C3D_FVec& eye, const C3D_FVec& lookAt, float slider,
                          int eyeSign) {
    batchState_ = BatchState{};
    for (auto& layout : morphLayouts_) layout.vertices = nullptr;
    nextMorphLayout_ = 0;
    texEnv_ = TexEnv::Unknown;
    eye_ = eye;
    if (eyeSign <= 0) {
        scratchUsed_ = 0;
        numClipped_ = numRuns_ = 0;
    }
    C3D_RenderTargetClear(target, C3D_CLEAR_ALL, fogOn_ ? fogClear_ : background_, 0);
    C3D_FrameDrawOn(target);
    if (fogOn_) {
        // Reversed depth (GPU_GREATER, depth map -1..0): the LUT is indexed with z flipped,
        // as in citro3d's FogLut_Exp.
        C3D_FogGasMode(GPU_FOG, GPU_PLAIN_DENSITY, true);
        C3D_FogColor(fogColor_);
        C3D_FogLutBind(&fogLut_);
    } else {
        C3D_FogGasMode(GPU_NO_FOG, GPU_PLAIN_DENSITY, false);
    }

    C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_SRC_ALPHA,
                   GPU_ONE_MINUS_SRC_ALPHA);
    C3D_CullFace(GPU_CULL_BACK_CCW);
    C3D_DepthMap(true, -1.0f, 0.0f);

    const float fovy = C3D_AngleFromDegrees(fovYDeg_);
    Mtx_PerspTilt(&projection_, fovy, C3D_AspectRatioTop, kNear, farPlane_, false);
    applyStereo(projection_, slider, eyeSign, kNear);
    // citro2d rebinds its own shader/attributes/texenv every frame, so rebind ours.
    combined_ = activeQuality().fast && programs_[kModeCount + kModeStatic].dvlb &&
                programs_[kModeCount + kModeMorph].dvlb;
    mode_ = kModeNone;
    bindMode(kModeStatic);

    // Panda/Toontown world space: Z up, right-handed.
    C3D_Mtx view;
    Mtx_LookAt(&view, eye, lookAt, FVec3_New(0.0f, 0.0f, 1.0f), false);

    // Frustum planes from clip = P * V (Gribb/Hartmann). PICA clip z range is [-w, 0].
    C3D_Mtx clip;
    Mtx_Multiply(&clip, &projection_, &view);
    // Reuse the clip matrix we already need for culling. This removes
    // four dot products per vertex without another per-model multiply.
    modelBasis_ = combined_ ? clip : view;
    const C3D_FVec r0 = clip.r[0], r1 = clip.r[1], r2 = clip.r[2], r3 = clip.r[3];
    // Mtx_PerspTilt rotates x/y for the sideways framebuffer; both axes are bounded
    // by |x| <= w and |y| <= w, so the plane set is the same either way.
    frustum_[0] = normalizePlane(FVec4_Add(r3, r0));
    frustum_[1] = normalizePlane(FVec4_Subtract(r3, r0));
    frustum_[2] = normalizePlane(FVec4_Add(r3, r1));
    frustum_[3] = normalizePlane(FVec4_Subtract(r3, r1));
    frustum_[4] = normalizePlane(FVec4_Negate(r2)); // reversed depth, far at z = 0
    frustum_[kNearPlane] = normalizePlane(FVec4_Add(r3, r2)); // near at z = -w
    // Only the horizontal projection row changes between eyes.
    memcpy(otherEye_, frustum_, sizeof(frustum_));
    if (eyeSign && slider > 0) {
        C3D_Mtx other = projection_;
        applyStereo(other, slider, -eyeSign, kNear);
        C3D_FVec row;
        for (int i = 0; i < 4; ++i)
            row.c[i] = other.r[1].x*view.r[0].c[i] + other.r[1].y*view.r[1].c[i] +
                       other.r[1].z*view.r[2].c[i] + other.r[1].w*view.r[3].c[i];
        otherEye_[2] = normalizePlane(FVec4_Add(r3, row));
        otherEye_[3] = normalizePlane(FVec4_Subtract(r3, row));
    }
}

void Renderer::setFarPlane(float far) {
    const float next = far > 0.0f ? far : activeQuality().farPlane;
    if (next == farPlane_) return;
    farPlane_ = next;
    if (!fogOn_) return;
    const float r = fogRgb_[0], g = fogRgb_[1], b = fogRgb_[2];
    const float start = fogStart_, end = fogEnd_;
    fogOn_ = false; // setFog skips the LUT when the inputs have not changed
    setFog(r, g, b, start, end);
}

void Renderer::setFog(float r, float g, float b, float start, float end) {
    const auto byte = [](float v) { return u32((v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v) * 255.0f + 0.5f); };
    fogRgb_[0] = r;
    fogRgb_[1] = g;
    fogRgb_[2] = b;
    fogColor_ = byte(b) << 16 | byte(g) << 8 | byte(r);
    fogClear_ = byte(r) << 24 | byte(g) << 16 | byte(b) << 8 | 0xFF;
    if (fogOn_ && start == fogStart_ && end == fogEnd_ && farPlane_ == fogFar_) return;
    fogOn_ = true;
    fogStart_ = start;
    fogEnd_ = end;
    fogFar_ = farPlane_;
    // Like FogLut_Exp, but Panda's linear ramp: 1 (no fog) before start, 0 (all fog) past end.
    float data[256];
    for (int i = 0; i <= 128; i++) {
        const float dist = FogLut_CalcZ(i / 128.0f, kNear, farPlane_);
        float val = (end - dist) / (end - start);
        val = val < 0.0f ? 0.0f : val > 1.0f ? 1.0f : val;
        if (i < 128) data[i] = val;
        if (i > 0) data[i + 127] = val - data[i - 1];
    }
    FogLut_FromArray(&fogLut_, data);
}

void Renderer::endWorld() {
    batchState_ = BatchState{};
    mode_ = kModeNone;
    C3D_FogGasMode(GPU_NO_FOG, GPU_PLAIN_DENSITY, false);
    C3D_AlphaTest(false, GPU_ALWAYS, 0);
    C3D_DepthMap(true, -1.0f, 0.0f);
    C3D_CullFace(GPU_CULL_NONE);
}

bool Renderer::sphereVisible(const C3D_FVec& c, float radius) const {
    for (const C3D_FVec& p : frustum_) {
        if (p.x * c.x + p.y * c.y + p.z * c.z + p.w < -radius) return false;
    }
    return true;
}

bool Renderer::beginDraw(const float* lo, const float* hi, const C3D_Mtx* world) {
    // Bounding sphere in world space (bounds are axis-aligned in model space).
    const C3D_FVec localCenter = FVec4_New((lo[0] + hi[0]) * 0.5f, (lo[1] + hi[1]) * 0.5f, (lo[2] + hi[2]) * 0.5f, 1.0f);
    const C3D_FVec worldCenter = world ? Mtx_MultiplyFVec4(world, localCenter) : localCenter;
    const float dx = hi[0] - lo[0], dy = hi[1] - lo[1], dz = hi[2] - lo[2];
    float radius = 0.5f * sqrtf(dx * dx + dy * dy + dz * dz);
    // A scaled model (the Cog flats stretch a unit suit wall to the flat's size) grows its
    // sphere by the largest axis scale; scales <= 1 keep the model-space radius.
    if (world) {
        float scale2 = 1.0f;
        for (int c = 0; c < 3; ++c) {
            const float x = world->r[0].c[3 - c], y = world->r[1].c[3 - c], z = world->r[2].c[3 - c];
            const float s2 = x * x + y * y + z * z;
            if (s2 > scale2) scale2 = s2;
        }
        if (scale2 > 1.0f) radius *= sqrtf(scale2);
    }
    if (!sphereVisible(worldCenter, radius)) {
        stats_.modelsCulled++;
        return false;
    }
    if (!hasCommandSpace()) {
        stats_.modelsSkipped++;
        return false;
    }
    stats_.modelsDrawn++;
    return true;
}

void Renderer::setModelView(const C3D_Mtx* world, const float* posScale, const float* posOffset) {
    // modelView = [projection *] view * world * dequantize
    C3D_Mtx modelView;
    if (world) {
        C3D_Mtx worldQ;
        dequantizeWorld(worldQ.m, world->m, posScale, posOffset);
        actorProduct(modelView, modelBasis_, worldQ);
    } else {
        zoneModelView(modelView, modelBasis_, posScale, posOffset);
    }
    ++stats_.uniformUploads;
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, program(mode_).uModelView, &modelView);
}

Renderer::BatchRange Renderer::batchRange(const Model& model) const {
    // Zone submits every chunk in both passes. Skip empty passes before
    // culling, matrix setup and buffer binding. No ordering assumption.
    BatchRange range{0, model.numBatches()};
    if (onlyBatch_ >= 0) {
        const u32 first = u32(onlyBatch_);
        if (first >= range.end || batchCount_ > range.end - first) return {0, 0};
        range = {first, first + batchCount_};
    }
    if (blendPass_)
        while (range.first < range.end && !inBlendPass(model.batch(range.first), blendPass_)) ++range.first;
    return range;
}

void Renderer::drawModel(Model& model, const C3D_Mtx& world, const Tints* tints,
                         const C3D_Tex* const* slotTex, const BatchBounds* bounds) {
    drawStatic(model, world, tints, slotTex, bounds, nullptr);
}

static C3D_FVec localPlane(const C3D_FVec& n, const C3D_Mtx& q) {
    C3D_FVec plane;
    for (int i = 0; i < 4; ++i)
        plane.c[i] = n.x*q.r[0].c[i] + n.y*q.r[1].c[i] + n.z*q.r[2].c[i];
    plane.w += n.w;
    return plane;
}

void Renderer::beginExteriorPlan() {
    planStart_ = scratchUsed_;
    planning_ = true;
    planFailed_ = false;
}

bool Renderer::endExteriorPlan() {
    planning_ = false;
    if (planFailed_) {
        // The street will use the original facades. Nothing from this
        // plan was submitted, so additive effects can use the whole tail.
        scratchUsed_ = planStart_;
        numClipped_ = numRuns_ = 0;
    }
    return !planFailed_;
}

void Renderer::drawExterior(Model& model, const C3D_Mtx& world) {
    if (!model.loaded()) return;
    // Pull the normalized world plane back through placement and TTM
    // dequantization. Keep a small margin for int16 and PICA float rounding.
    const auto& n = frustum_[kNearPlane];
    C3D_Mtx q;
    dequantizeWorld(q.m, world.m, model.posScale(), model.posOffset());
    auto plane = localPlane(n, q);
    plane.w -= 0.03125f;
    const float radius = 32768.f * (fabsf(plane.x) + fabsf(plane.y) + fabsf(plane.z));
    if (!std::isfinite(radius) || !std::isfinite(plane.w) || plane.w < -radius) return;
    if (planning_) {
        if (plane.w >= radius) return;
        const auto range = batchRange(model);
        for (u32 i = range.first; !planFailed_ && i < range.end; ++i)
            if (!prepareClip(model, model.batch(i), q)) planFailed_ = true;
        return;
    }
    drawStatic(model, world, nullptr, nullptr, nullptr, plane.w < radius ? &q : nullptr);
}

void Renderer::drawStatic(Model& model, const C3D_Mtx& world, const Tints* tints, const C3D_Tex* const* slotTex,
                          const BatchBounds* bounds, const C3D_Mtx* clip) {
    if (!model.loaded()) return;
    auto range = batchRange(model);
    range.clip = clip;
    if (range.first == range.end) return;
    // Only the staged, unplaced zone meshes have world-space batch bounds.
    // Fall back to the full transform if a caller supplies a placement.
    if (bounds && identityWorld(world)) {
        // A large sphere can pass even if every batch in this pass is
        // clipped. Avoid all setup when there is nothing to submit.
        range.bounds = bounds;
        for (; range.first < range.end; ++range.first) {
            if (!inBlendPass(model.batch(range.first), blendPass_)) continue;
            if (batchVisible(bounds[range.first], frustum_)) break;
        }
        if (range.first == range.end) {
            ++stats_.modelsCulled;
            return;
        }
    }
    const C3D_Mtx* transform = range.bounds ? nullptr : &world;
    if (!beginDraw(model.boundsMin(), model.boundsMax(), transform)) return;
    bindMode(kModeStatic);
    setModelView(transform, model.posScale(), model.posOffset());
    if (program(kModeStatic).uUvShift >= 0 && batchState_.uploadUvShift(uvShift_)) {
        ++stats_.uniformUploads;
        C3D_FVUnifSet(GPU_VERTEX_SHADER, program(kModeStatic).uUvShift, uvShift_[0], uvShift_[1], 0, 0);
    }

    const u8* vbase = static_cast<const u8*>(model.vertices());
    if (!clip && model.absoluteIndices() && batchState_.bindGeometry(model.vertices())) {
        C3D_BufInfo* buf = C3D_GetBufInfo();
        ++stats_.bufferBinds;
        BufInfo_Init(buf);
        BufInfo_Add(buf, vbase, kVertexStride, 3, 0x210);
    }
    if (!model.absoluteIndices()) batchState_.geometryValid=false;
    drawBatches(model, range, tints, slotTex, !model.absoluteIndices());
}

void Renderer::drawSky(Model& model, const C3D_Mtx& world, bool fogged) {
    if (!model.loaded()) return;
    const bool fogOff = fogOn_ && !fogged;
    if (fogOff) C3D_FogGasMode(GPU_NO_FOG, GPU_PLAIN_DENSITY, false);
    skyPass_ = true;
    batchState_.blend = -1;
    drawModel(model, world);
    skyPass_ = false;
    batchState_.blend = -1; // the next batch restores its depth test
    if (fogOff) C3D_FogGasMode(GPU_FOG, GPU_PLAIN_DENSITY, true);
}

void Renderer::bindMorphBuffers(const void* vertices, const void* a, const void* b, bool sharedPose) {
    if (!batchState_.bindMorph(vertices, a, b)) return;
    ++stats_.bufferBinds;
    if (sharedPose) {
        for (auto& layout : morphLayouts_) {
            if (layout.vertices == vertices && layout.a == a && layout.b == b) {
                C3D_SetBufInfo(&layout.buffers);
                return;
            }
        }
    }
    C3D_BufInfo* buf = C3D_GetBufInfo();
    BufInfo_Init(buf);
    BufInfo_Add(buf, vertices, kVertexStride, 3, 0x210);
    BufInfo_Add(buf, a, kMorphStride, 1, 0x3);
    BufInfo_Add(buf, b, kMorphStride, 1, 0x4);
    if (sharedPose) {
        auto& layout = morphLayouts_[nextMorphLayout_];
        if (++nextMorphLayout_ == kMorphLayouts) nextMorphLayout_ = 0;
        layout.vertices = vertices;
        layout.a = a;
        layout.b = b;
        layout.buffers = *buf;
    }
}

void Renderer::drawMorph(Model& model, const Anim& anim, u32 frameA, u32 frameB, float blend, const C3D_Mtx& world,
                         const Tints* tints, const C3D_Tex* const* slotTex, bool sharedPose) {
    // Morph draws bind one vertex buffer per model, so they need absolute indices.
    if (!model.loaded() || !anim.loaded() || !model.absoluteIndices() || anim.numVertices() != model.numVertices()) {
        return;
    }
    const auto range = batchRange(model);
    if (range.first == range.end) return;
    float lo[3], hi[3];
    for (int i = 0; i < 3; i++) {
        lo[i] = anim.posOffset()[i] - 32767.0f * anim.posScale()[i];
        hi[i] = anim.posOffset()[i] + 32767.0f * anim.posScale()[i];
    }
    if (!beginDraw(lo, hi, &world)) return;
    bindMode(kModeMorph);
    setModelView(&world, anim.posScale(), anim.posOffset());
    if (!morphBlendValid_ || morphBlend_ != blend) {
        ++stats_.uniformUploads;
        C3D_FVUnifSet(GPU_VERTEX_SHADER, program(kModeMorph).uBlend, blend, 0.0f, 0.0f, 0.0f);
        morphBlend_ = blend;
        morphBlendValid_ = true;
    }

    bindMorphBuffers(model.vertices(), anim.frame(frameA), anim.frame(frameB), sharedPose);
    drawBatches(model, range, tints, slotTex, false);
}

void Renderer::bindTexture(const C3D_Tex* tex) {
    if (!batchState_.bindTexture(tex)) return;
    if (tex) {
        ++stats_.textureBinds;
        C3D_TexBind(0, const_cast<C3D_Tex*>(tex));
    }
    // The combiner depends on the sampling rule, not the texture address.
    // Keep it across texture and vertex shader changes within this eye.
    const TexEnv next = !tex ? TexEnv::Solid : tex->fmt == GPU_A8 ? TexEnv::Alpha : TexEnv::Color;
    if (texEnv_ == next) return;
    texEnv_ = next;
    C3D_TexEnv* env = C3D_GetTexEnv(0);
    C3D_TexEnvInit(env);
    if (next == TexEnv::Alpha) {
        // A8 lettering needs vertex RGB. The PICA returns black RGB for A8.
        C3D_TexEnvSrc(env, C3D_RGB, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
        C3D_TexEnvFunc(env, C3D_RGB, GPU_REPLACE);
        C3D_TexEnvSrc(env, C3D_Alpha, GPU_TEXTURE0, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
        C3D_TexEnvFunc(env, C3D_Alpha, GPU_MODULATE);
    } else if (next == TexEnv::Color) {
        C3D_TexEnvSrc(env, C3D_Both, GPU_TEXTURE0, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
        C3D_TexEnvFunc(env, C3D_Both, GPU_MODULATE);
    } else {
        C3D_TexEnvSrc(env, C3D_Both, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
        C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);
    }
}

bool Renderer::drawAdditive(const C3D_Mtx& world, const float (*xyz)[3], const u8 (*rgba)[4], u32 numVertices,
                            const u16* indices, u32 numIndices, bool twoSided) {
    if (!scratch_ || numVertices == 0 || numIndices < 3) return true;
    const u32 vertBytes = (numVertices * kVertexStride + 15) & ~15u;
    const u32 indexBytes = (numIndices * 2 + 15) & ~15u;
    if (scratchUsed_ + vertBytes + indexBytes > kScratchBytes) return false;
    float lo[3], hi[3];
    for (int c = 0; c < 3; c++) lo[c] = hi[c] = xyz[0][c];
    for (u32 v = 1; v < numVertices; v++)
        for (int c = 0; c < 3; c++) {
            if (xyz[v][c] < lo[c]) lo[c] = xyz[v][c];
            if (xyz[v][c] > hi[c]) hi[c] = xyz[v][c];
        }
    if (!beginDraw(lo, hi, &world)) return true;
    // Quantize like a baked model: world = q * scale + offset.
    float scale[3], offset[3];
    for (int c = 0; c < 3; c++) {
        offset[c] = (lo[c] + hi[c]) * 0.5f;
        const float half = (hi[c] - lo[c]) * 0.5f;
        scale[c] = half > 0.0f ? half / 32767.0f : 1.0f;
    }
    u8* vdst = scratch_ + scratchUsed_;
    for (u32 v = 0; v < numVertices; v++) {
        s16* p = reinterpret_cast<s16*>(vdst + v * kVertexStride);
        for (int c = 0; c < 3; c++) p[c] = s16(lrintf((xyz[v][c] - offset[c]) / scale[c]));
        p[3] = 0;
        p[4] = p[5] = 0; // uv
        std::memcpy(p + 6, rgba[v], 4);
    }
    u16* idst = reinterpret_cast<u16*>(vdst + vertBytes);
    std::memcpy(idst, indices, numIndices * 2);
    GSPGPU_FlushDataCache(vdst, vertBytes + indexBytes);
    scratchUsed_ += vertBytes + indexBytes;

    bindMode(kModeStatic);
    setModelView(&world, scale, offset);
    static const float kWhite[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    if (batchState_.uploadTint(kWhite)) {
        ++stats_.uniformUploads;
        C3D_FVUnifSet(GPU_VERTEX_SHADER, program(kModeStatic).uTint, 1.0f, 1.0f, 1.0f, 1.0f);
    }
    bindTexture(nullptr);
    C3D_AlphaTest(false, GPU_ALWAYS, 0);
    C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_COLOR);
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ONE, GPU_ZERO, GPU_ONE);
    batchState_.blend = -1; // the next batch restores alpha test and depth write
    if (batchState_.layer != 0) {
        C3D_DepthMap(true, -1.0f, 0.0f);
        batchState_.layer = 0;
    }
    const int cull = twoSided ? GPU_CULL_NONE : GPU_CULL_BACK_CCW;
    if (cull != batchState_.cull) {
        C3D_CullFace(static_cast<GPU_CULLMODE>(cull));
        batchState_.cull = cull;
    }
    C3D_BufInfo* buf = C3D_GetBufInfo();
    ++stats_.bufferBinds;
    BufInfo_Init(buf);
    BufInfo_Add(buf, vdst, kVertexStride, 3, 0x210);
    batchState_.geometryValid = false;
    C3D_DrawElements(GPU_TRIANGLES, numIndices, C3D_UNSIGNED_SHORT, idst);
    stats_.drawCalls++;
    stats_.triangles += numIndices / 3;
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_SRC_ALPHA,
                   GPU_ONE_MINUS_SRC_ALPHA);
    return true;
}

const Renderer::ClipBatch* Renderer::prepareClip(const Model& model, const Batch& batch, const C3D_Mtx& q) {
    auto near = localPlane(frustum_[kNearPlane], q);
    near.w -= 0.03125f;
    // Side rejection depends on placement too. Parallel walls can share
    // the same near plane while appearing on opposite sides of the screen.
    for (unsigned i = 0; i < numClipped_; ++i) {
        const auto& entry = clipBatches_[i];
        if (entry.batch == &batch && !memcmp(&entry.plane, &near, sizeof(near)) &&
            !memcmp(&entry.placement, &q, sizeof(q))) return &entry;
    }
    if (numClipped_ == sizeof(clipBatches_)/sizeof(ClipBatch) ||
        batch.firstIndex > model.numTriangles()*3 ||
        batch.numIndices > model.numTriangles()*3 - batch.firstIndex) return nullptr;
    C3D_FVec sides[7];
    for (int i = 0; i < 5; ++i) sides[i] = localPlane(frustum_[i], q);
    sides[5] = localPlane(otherEye_[2], q);
    sides[6] = localPlane(otherEye_[3], q);
    const auto* src = static_cast<const u8*>(model.vertices());
    const u32 base = model.absoluteIndices() ? 0 : batch.firstVertex;
    if (base > model.numVertices()) return nullptr;
    const auto* indices = model.indices() + batch.firstIndex;
    unsigned end = numRuns_;
    u32 bytes = 0;
    for (u32 i = 0; i + 2 < batch.numIndices; i += 3) {
        ClipVertex tri[3];
        int inside = 0;
        auto distance = [](const C3D_FVec& plane, const ClipVertex& v) {
            return plane.x*v.pos[0] + plane.y*v.pos[1] + plane.z*v.pos[2] + plane.w;
        };
        for (int j = 0; j < 3; ++j) {
            if (indices[i + j] >= model.numVertices() - base) return nullptr;
            const u32 index = base + indices[i + j];
            memcpy(&tri[j], src + index*kVertexStride, kVertexStride);
            inside += distance(near, tri[j]) >= 0;
        }
        if (!inside) continue;
        auto outside = [&](int k) {
            for (const auto& v : tri) if (distance(sides[k], v) >= -0.5f) return false;
            return true;
        };
        if (outside(0) || outside(1) || outside(4) ||
            ((outside(2) || outside(3)) && (outside(5) || outside(6)))) continue;
        ClipRun* last = end > numRuns_ ? &clipRuns_[end-1] : nullptr;
        if (inside == 3) {
            if (!hasArea(tri[0], tri[1], tri[2])) continue;
            if (last && last->indices && last->indices + last->count == indices + i) {
                last->count += 3;
                continue;
            }
            if (end == sizeof(clipRuns_)/sizeof(ClipRun)) return nullptr;
            clipRuns_[end++] = {indices + i, src + base*kVertexStride, 3};
        } else {
            ClipVertex clipped[6];
            const u32 n = clipTriangle(near, tri, clipped);
            if (!n) continue;
            if (!scratch_ || n*kVertexStride > kScratchBytes - scratchUsed_ - bytes) return nullptr;
            u8* dst = scratch_ + scratchUsed_ + bytes;
            if (last && !last->indices) last->count += n;
            else {
                if (end == sizeof(clipRuns_)/sizeof(ClipRun)) return nullptr;
                clipRuns_[end++] = {nullptr, dst, n};
            }
            memcpy(dst, clipped, n*kVertexStride);
            bytes += n*kVertexStride;
        }
    }
    if (bytes) GSPGPU_FlushDataCache(scratch_ + scratchUsed_, bytes);
    scratchUsed_ += bytes;
    auto& entry = clipBatches_[numClipped_++];
    entry = {&batch, q, near, numRuns_, end};
    numRuns_ = end;
    return &entry;
}

void Renderer::drawClipped(const Model& model, const Batch& batch, const C3D_Mtx& q) {
    const auto* plan = prepareClip(model, batch, q);
    if (!plan) { ++stats_.modelsSkipped; return; }
    for (unsigned i = plan->first; i < plan->end; ++i) {
        if (!hasCommandSpace()) { ++stats_.modelsSkipped; return; }
        const auto& run = clipRuns_[i];
        C3D_BufInfo* buf = C3D_GetBufInfo();
        BufInfo_Init(buf);
        BufInfo_Add(buf, run.vertices, kVertexStride, 3, 0x210);
        batchState_.geometryValid = false;
        ++stats_.bufferBinds;
        if (run.indices) C3D_DrawElements(GPU_TRIANGLES, run.count, C3D_UNSIGNED_SHORT, run.indices);
        else C3D_DrawArrays(GPU_TRIANGLES, 0, run.count);
        ++stats_.drawCalls;
        stats_.triangles += run.count / 3;
    }
}

void Renderer::drawBatches(Model& model, BatchRange range, const Tints* tints, const C3D_Tex* const* slotTex,
                           bool perBatchBuffer) {
    const int uTint = program(mode_).uTint;
    const u8* vbase = static_cast<const u8*>(model.vertices());

    for (u32 i = range.first; i < range.end; i++) {
        const Batch& b = model.batch(i);
        if (!b.numIndices) continue; // completely masked street batch
        // The first batch has already passed both tests before model setup.
        if (i != range.first) {
            if (!inBlendPass(b, blendPass_)) continue;
            if (range.bounds && !batchVisible(range.bounds[i], frustum_)) continue;
            // One large zone model can span hundreds of batches.
            if (!hasCommandSpace()) {
                ++stats_.modelsSkipped;
                return;
            }
        }
        const bool base = !tints || !b.tint;
        const float* color = base ? baseTint_ : tints->rgba[b.tint];
        if (batchState_.uploadTint(color, base)) {
            ++stats_.uniformUploads;
            C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, color[0], color[1], color[2], color[3]);
        }

        const C3D_Tex* tex = b.texture == 0xFFFF ? nullptr : model.texture(b.texture);
        if (slotTex && b.texSlot && b.texSlot < kTexSlotCount && slotTex[b.texSlot]) tex = slotTex[b.texSlot];
        bindTexture(tex);

        if (b.blend != batchState_.blend) {
            C3D_AlphaTest(b.blend == kBlendAlphaTest, GPU_GREATER, 127);
            if (skyPass_) C3D_DepthTest(true, GPU_ALWAYS, GPU_WRITE_COLOR);
            else C3D_DepthTest(true, GPU_GREATER, b.blend == kBlendAlpha ? GPU_WRITE_COLOR : GPU_WRITE_ALL);
            batchState_.blend = b.blend;
        }
        if (b.layer != batchState_.layer) {
            C3D_DepthMap(true, -1.0f, kLayerDepthBias * b.layer);
            batchState_.layer = b.layer;
        }
        const int cull = (b.flags & 1) ? GPU_CULL_NONE : GPU_CULL_BACK_CCW;
        if (cull != batchState_.cull) {
            C3D_CullFace(static_cast<GPU_CULLMODE>(cull));
            batchState_.cull = cull;
        }

        if (range.clip) {
            drawClipped(model, b, *range.clip);
            continue;
        }
        if (perBatchBuffer) {
            C3D_BufInfo* buf = C3D_GetBufInfo();
            ++stats_.bufferBinds;
            BufInfo_Init(buf);
            BufInfo_Add(buf, vbase + b.firstVertex * kVertexStride, kVertexStride, 3, 0x210);
        }
        C3D_DrawElements(GPU_TRIANGLES, b.numIndices, C3D_UNSIGNED_SHORT, model.indices() + b.firstIndex);

        stats_.drawCalls++;
        stats_.triangles += b.numIndices / 3;
    }

    // Keep cached state across models. endWorld restores the citro2d boundary.
}

} // namespace tt::render
