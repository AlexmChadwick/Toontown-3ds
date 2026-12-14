#include "render/renderer.h"

#include "render/quality.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

#include "core/log.h"
#include "core/memory.h"
#include "morph_shbin.h"
#include "render/cmd_span.h"
#include "render/stereo_replay.h"
#include "world_shbin.h"

// citro3d's own state flush (emits every dirty register group). Not in its public headers,
// but exported by libcitro3d: beginWorld uses it to put the stereo span boundaries after the
// framebuffer bind.
extern "C" void C3Di_UpdateContext(void);

namespace tt::render {

namespace {

constexpr u32 kVertexStride = 16;
constexpr u32 kMorphStride = 8; // tta frame vertex: s16 x, y, z, pad
// Depth bias per "draw in front" layer (eyes over face, pupils over eyes).
// Positive = nearer, because citro3d's perspective + GPU_GREATER is reversed-Z.
constexpr float kLayerDepthBias = 0.00005f;
// Leave headroom in the command buffer: citro3d panics on overflow.
constexpr float kCmdBufLimit = 0.9f;
// drawAdditive's per-frame ring: a laser field of nine numbers is about 1,100 vertices.
constexpr u32 kScratchBytes = 64 * 1024;

constexpr u32 kDisplayTransferFlags =
    GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) |
    GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8) |
    GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO);

C3D_FVec normalizePlane(C3D_FVec p) {
    const float len = sqrtf(p.x * p.x + p.y * p.y + p.z * p.z);
    return FVec4_New(p.x / len, p.y / len, p.z / len, p.w / len);
}

// Frustum planes from clip = P * V (Gribb/Hartmann). PICA clip z range is [-w, 0].
void buildFrustum(const C3D_Mtx& projection, const C3D_Mtx& view, C3D_FVec out[6]) {
    C3D_Mtx clip;
    Mtx_Multiply(&clip, &projection, &view);
    const C3D_FVec r0 = clip.r[0], r1 = clip.r[1], r2 = clip.r[2], r3 = clip.r[3];
    // Mtx_PerspTilt rotates x/y for the sideways framebuffer; both axes are bounded
    // by |x| <= w and |y| <= w, so the plane set is the same either way.
    out[0] = normalizePlane(FVec4_Add(r3, r0));
    out[1] = normalizePlane(FVec4_Subtract(r3, r0));
    out[2] = normalizePlane(FVec4_Add(r3, r1));
    out[3] = normalizePlane(FVec4_Subtract(r3, r1));
    out[4] = normalizePlane(FVec4_Negate(r2)); // z <= 0
    out[5] = normalizePlane(FVec4_Add(r3, r2)); // z >= -w
}

bool planesHold(const C3D_FVec (&planes)[6], const C3D_FVec& c, float radius) {
    for (const C3D_FVec& p : planes) {
        if (p.x * c.x + p.y * c.y + p.z * c.z + p.w < -radius) return false;
    }
    return true;
}

FrameStats operator-(const FrameStats& a, const FrameStats& b) {
    FrameStats d;
    d.uniformUploads = a.uniformUploads - b.uniformUploads;
    d.textureBinds = a.textureBinds - b.textureBinds;
    d.bufferBinds = a.bufferBinds - b.bufferBinds;
    d.drawCalls = a.drawCalls - b.drawCalls;
    d.triangles = a.triangles - b.triangles;
    d.modelsDrawn = a.modelsDrawn - b.modelsDrawn;
    d.modelsCulled = a.modelsCulled - b.modelsCulled;
    d.modelsSkipped = a.modelsSkipped - b.modelsSkipped;
    return d;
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
    spanArena_ = static_cast<u32*>(malloc(kSpanArenaWords * sizeof(u32)));
    if (!spanArena_) TT_LOG("renderer: no span arena, zone chunks draw batch by batch");
    morphArena_ = static_cast<u32*>(malloc(kMorphArenaWords * sizeof(u32)));
    morphSpans_ = static_cast<MorphSpan*>(malloc(kMorphSlots * sizeof(MorphSpan)));
    if (!morphArena_ || !morphSpans_) {
        free(morphArena_);
        free(morphSpans_);
        morphArena_ = nullptr;
        morphSpans_ = nullptr;
        TT_LOG("renderer: no morph span arena, actors draw batch by batch");
    }
    resetMorphSpans();
    if (!loadProgram(world_shbin, world_shbin_size, &programs_[kModeStatic])) return false;
    if (!loadProgram(morph_shbin, morph_shbin_size, &programs_[kModeMorph])) return false;
    replayable_ = true;
    for (const Program& p : programs_)
        if (p.uProjection != int(kReplayProjectionReg)) replayable_ = false;
    if (!replayable_) TT_LOG("renderer: projection not at c%lu, stereo draws both eyes", (unsigned long)kReplayProjectionReg);
    return true;
}

bool Renderer::loadProgram(const u8* shbin, u32 size, Program* out) {
    out->dvlb = DVLB_ParseFile(reinterpret_cast<u32*>(const_cast<u8*>(shbin)), size);
    if (!out->dvlb) return false;
    shaderProgramInit(&out->program);
    shaderProgramSetVsh(&out->program, &out->dvlb->DVLE[0]);
    out->uProjection = shaderInstanceGetUniformLocation(out->program.vertexShader, "projection");
    out->uModelView = shaderInstanceGetUniformLocation(out->program.vertexShader, "modelView");
    out->uTint = shaderInstanceGetUniformLocation(out->program.vertexShader, "tint");
    out->uBlend = shaderInstanceGetUniformLocation(out->program.vertexShader, "blend");
    out->uUvShift = shaderInstanceGetUniformLocation(out->program.vertexShader, "uvShift");
    return true;
}

void Renderer::shutdown() {
    free(spanArena_);
    spanArena_ = nullptr;
    resetSpans();
    free(morphArena_);
    free(morphSpans_);
    morphArena_ = nullptr;
    morphSpans_ = nullptr;
    morphCount_ = morphUsed_ = 0;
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
    batchState_.tintValid = false;
    batchState_.uvShiftValid = false;
    batchState_.geometryValid = false;
    const Program& p = programs_[mode];
    C3D_BindProgram(const_cast<shaderProgram_s*>(&p.program));
    C3D_AttrInfo* attr = C3D_GetAttrInfo();
    AttrInfo_Init(attr);
    AttrInfo_AddLoader(attr, 0, GPU_SHORT, 4);         // position (w = pad, overridden in shader)
    AttrInfo_AddLoader(attr, 1, GPU_SHORT, 2);         // uv
    AttrInfo_AddLoader(attr, 2, GPU_UNSIGNED_BYTE, 4); // rgba
    if (mode == kModeMorph) {
        AttrInfo_AddLoader(attr, 3, GPU_SHORT, 4); // frame A position
        AttrInfo_AddLoader(attr, 4, GPU_SHORT, 4); // frame B position
    }
    ++stats_.uniformUploads;
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, p.uProjection, &projection_);
}

void Renderer::applyWorldState() {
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

    // citro2d rebinds its own shader/attributes/texenv every frame, so rebind ours.
    batchState_ = BatchState{};
    mode_ = kModeNone;
    bindMode(kModeStatic);
}

void Renderer::closeRecording() {
    if (!recording_.open) return;
    recording_.open = false;
    // End the left pass in the state this eye's beginWorld sets, so after the copy the GPU
    // and citro3d's cached register groups agree (citro3d re-emits whole groups from its cache).
    applyWorldState();
    C3Di_UpdateContext();
    u32* base = nullptr;
    GPUCMD_GetBuffer(&base, nullptr, &recording_.end);
    recording_.valid = base == recording_.base && recording_.end >= recording_.start;
    recording_.statsEnd = stats_;
}

void Renderer::beginWorld(C3D_RenderTarget* target, const C3D_FVec& eye, const C3D_FVec& lookAt, float iod,
                          int eyeSign) {
    if (eyeSign > 0) closeRecording();
    else recording_ = Recording{};
    eye_ = eye;
    if (eyeSign <= 0) scratchUsed_ = 0; // the right eye reuses the left eye's frame
    C3D_RenderTargetClear(target, C3D_CLEAR_ALL, fogOn_ ? fogClear_ : background_, 0);
    C3D_FrameDrawOn(target);
    drawnInTarget_ = false;

    const float fovy = C3D_AngleFromDegrees(fovYDeg_);
    if (eyeSign == 0) {
        Mtx_PerspTilt(&projection_, fovy, C3D_AspectRatioTop, kNear, farPlane_, false);
    } else {
        Mtx_PerspStereoTilt(&projection_, fovy, C3D_AspectRatioTop, kNear, farPlane_, eyeSign * iod, 2.0f, false);
    }
    applyWorldState();

    // Panda/Toontown world space: Z up, right-handed.
    Mtx_LookAt(&view_, eye, lookAt, FVec3_New(0.0f, 0.0f, 1.0f), false);
    buildFrustum(projection_, view_, frustum_);
    stereoCull_ = eyeSign != 0;
    if (stereoCull_) {
        // Cull against both eyes: the right eye may replay the left eye's draws.
        C3D_Mtx other;
        Mtx_PerspStereoTilt(&other, fovy, C3D_AspectRatioTop, kNear, farPlane_, -eyeSign * iod, 2.0f, false);
        buildFrustum(other, view_, otherFrustum_);
        C3Di_UpdateContext(); // framebuffer and state now, not inside the left eye's span
        if (eyeSign < 0 && replayable_) {
            GPUCMD_GetBuffer(&recording_.base, nullptr, &recording_.start);
            recording_.open = true;
            recording_.statsStart = stats_;
        }
    }
}

bool Renderer::replayLeftEye() {
    const bool valid = recording_.valid;
    recording_.valid = false;
    stats_.replayRefused = 1;
    if (!valid) return false;
    u32* buf = nullptr;
    u32 size = 0, offset = 0;
    GPUCMD_GetBuffer(&buf, &size, &offset);
    const u32 count = recording_.end - recording_.start;
    stats_.replayRefused = 2;
    if ((count | offset | recording_.start) & 1) return false; // commands are 8-byte aligned
    stats_.replayRefused = 3;
    if (float(offset + count) > kCmdBufLimit * float(size)) return false;
    stats_.replayRefused = 4;
    const u32* src = recording_.base + recording_.start;
    u32* dst = buf + offset;
    if (dst < src + count) return false; // the copy goes after the span
    memcpy(dst, src, count * sizeof(u32));
    u32 projection[16];
    memcpy(projection, projection_.r, sizeof projection);
    // A refused span leaves the offset alone, so the partial copy is overwritten.
    u32 refusedReg = 0;
    if (!patchStereoReplay(dst, count, projection, &refusedReg)) {
        stats_.replayRefused = 0x10000 | refusedReg;
        return false;
    }
    stats_.replayRefused = 0;
    GPUCMD_SetBufferOffset(offset + count);
    const FrameStats d = recording_.statsEnd - recording_.statsStart;
    stats_.uniformUploads += d.uniformUploads;
    stats_.textureBinds += d.textureBinds;
    stats_.bufferBinds += d.bufferBinds;
    stats_.drawCalls += d.drawCalls;
    stats_.triangles += d.triangles;
    stats_.modelsDrawn += d.modelsDrawn;
    stats_.modelsCulled += d.modelsCulled;
    stats_.modelsSkipped += d.modelsSkipped;
    stats_.replayWords += count;
    return true;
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
    return planesHold(frustum_, c, radius) || (stereoCull_ && planesHold(otherFrustum_, c, radius));
}

bool Renderer::beginDraw(const float* lo, const float* hi, const C3D_Mtx& world) {
    // Bounding sphere in world space (bounds are axis-aligned in model space).
    const C3D_FVec localCenter = FVec4_New((lo[0] + hi[0]) * 0.5f, (lo[1] + hi[1]) * 0.5f, (lo[2] + hi[2]) * 0.5f, 1.0f);
    const C3D_FVec worldCenter = Mtx_MultiplyFVec4(&world, localCenter);
    const float dx = hi[0] - lo[0], dy = hi[1] - lo[1], dz = hi[2] - lo[2];
    float radius = 0.5f * sqrtf(dx * dx + dy * dy + dz * dz);
    // A scaled model (the Cog flats stretch a unit suit wall to the flat's size) grows its
    // sphere by the largest axis scale; scales <= 1 keep the model-space radius.
    float scale2 = 1.0f;
    for (int c = 0; c < 3; ++c) {
        const float x = world.r[0].c[3 - c], y = world.r[1].c[3 - c], z = world.r[2].c[3 - c];
        const float s2 = x * x + y * y + z * z;
        if (s2 > scale2) scale2 = s2;
    }
    if (scale2 > 1.0f) radius *= sqrtf(scale2);
    if (!sphereVisible(worldCenter, radius)) {
        stats_.modelsCulled++;
        return false;
    }
    if (C3D_GetCmdBufUsage() > kCmdBufLimit) {
        stats_.modelsSkipped++;
        return false;
    }
    stats_.modelsDrawn++;
    return true;
}

void Renderer::setModelView(const C3D_Mtx& world, const float* posScale, const float* posOffset) {
    // modelView = view * world * dequantize
    C3D_Mtx worldQ, modelView;
    dequantizeWorld(worldQ.m, world.m, posScale, posOffset);
    Mtx_Multiply(&modelView, &view_, &worldQ);
    ++stats_.uniformUploads;
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, programs_[mode_].uModelView, &modelView);
}

void Renderer::drawModel(Model& model, const C3D_Mtx& world, const Tints* tints, const C3D_Tex* const* slotTex) {
    if (!tints && !slotTex) drawModelCached(model, world);
    else drawModelDirect(model, world, tints, slotTex);
}

void Renderer::drawModelDirect(Model& model, const C3D_Mtx& world, const Tints* tints,
                               const C3D_Tex* const* slotTex) {
    if (!model.loaded()) return;
    if (!beginDraw(model.boundsMin(), model.boundsMax(), world)) return;
    bindMode(kModeStatic);
    setModelView(world, model.posScale(), model.posOffset());
    if (programs_[kModeStatic].uUvShift >= 0 && batchState_.uploadUvShift(uvShift_)) {
        ++stats_.uniformUploads;
        C3D_FVUnifSet(GPU_VERTEX_SHADER, programs_[kModeStatic].uUvShift, uvShift_[0], uvShift_[1], 0, 0);
    }

    const u8* vbase = static_cast<const u8*>(model.vertices());
    if (model.absoluteIndices() && batchState_.bindGeometry(model.vertices())) {
        C3D_BufInfo* buf = C3D_GetBufInfo();
        ++stats_.bufferBinds;
        BufInfo_Init(buf);
        BufInfo_Add(buf, vbase, kVertexStride, 3, 0x210);
    }
    if (!model.absoluteIndices()) batchState_.geometryValid=false;
    drawBatches(model, tints, slotTex, !model.absoluteIndices());
}

u32 Renderer::spanHash(const Model& model) const {
    u32 h = static_cast<u32>(reinterpret_cast<uintptr_t>(&model)) >> 3;
    h = h * 2654435761u + u32(blendPass_) * 40503u + (fogOn_ ? 1u : 0u);
    return (h >> 16 ^ h) & (kSpanSlots - 1);
}

// The slot of (model, pass, fog): its entry, or the empty slot where it would go.
Renderer::Span* Renderer::findSpan(const Model& model) {
    const u8 pass = static_cast<u8>(blendPass_);
    for (u32 i = spanHash(model), n = 0; n < kSpanSlots; ++n, i = (i + 1) & (kSpanSlots - 1)) {
        Span& e = spans_[i];
        if (!e.model || (e.model == &model && e.pass == pass && e.fog == fogOn_)) return &e;
    }
    return nullptr;
}

void Renderer::resetSpans() {
    for (Span& e : spans_) e = Span{};
    spanCount_ = spanUsed_ = 0;
}

bool Renderer::copySpan(const Span& span) {
    // The copy goes where citro3d would have put these words: flush the model view (and anything
    // else pending) first, so the span lands in the state it was recorded after.
    C3Di_UpdateContext();
    if (span.words) {
        if (!copyWords(spanArena_ + span.offset, span.words)) return false;
        // The GPU now has the span's last batch state, citro3d's cache the state before it.
        // Forget ours, so the next batch drawn the usual way sets every group again from
        // citro3d's cache (a later copy needs nothing: each span sets its own state). The span
        // writes no uniform but the tint, so the UV shift stays.
        BatchState next;
        next.uvShiftValid = batchState_.uvShiftValid;
        next.uvShift[0] = batchState_.uvShift[0];
        next.uvShift[1] = batchState_.uvShift[1];
        batchState_ = next;
    }
    stats_.bufferBinds += span.bufferBinds;
    stats_.drawCalls += span.draws;
    stats_.triangles += span.triangles;
    stats_.textureBinds += span.textureBinds;
    stats_.uniformUploads += span.uniformUploads;
    stats_.spanCopies++;
    return true;
}

bool Renderer::copyWords(const u32* words, u32 count) {
    u32* buf = nullptr;
    u32 size = 0, offset = 0;
    GPUCMD_GetBuffer(&buf, &size, &offset);
    if (offset & 1) return false;
    if (float(offset + count) > kCmdBufLimit * float(size)) return false;
    memcpy(buf + offset, words, count * sizeof(u32));
    GPUCMD_SetBufferOffset(offset + count);
    return true;
}

void Renderer::recordSpan(Model& model) {
    // Everything pending (the model view) goes out before the span, and every batch state is
    // forced inside it, so the words do not depend on what was bound before.
    C3Di_UpdateContext();
    u32* base = nullptr;
    u32 start = 0;
    GPUCMD_GetBuffer(&base, nullptr, &start);
    const FrameStats before = stats_;
    BatchState forced;
    forced.uvShiftValid = batchState_.uvShiftValid;
    forced.uvShift[0] = batchState_.uvShift[0];
    forced.uvShift[1] = batchState_.uvShift[1];
    batchState_ = forced;
    drawBatchesBound(model);
    u32* baseAfter = nullptr;
    u32 end = 0;
    GPUCMD_GetBuffer(&baseAfter, nullptr, &end);
    if (!spanArena_ || baseAfter != base || end < start || ((start | end) & 1)) return;
    const u32 words = end - start;
    Span span;
    span.model = &model;
    span.revision = model.revision();
    span.pass = static_cast<u8>(blendPass_);
    span.fog = fogOn_;
    span.draws = stats_.drawCalls - before.drawCalls;
    span.triangles = stats_.triangles - before.triangles;
    span.textureBinds = stats_.textureBinds - before.textureBinds;
    span.uniformUploads = stats_.uniformUploads - before.uniformUploads;
    span.bufferBinds = stats_.bufferBinds - before.bufferBinds;
    span.words = words;
    if (words) {
        bool needTexture = false;
        for (u32 i = 0; i < model.numBatches(); ++i) {
            const Batch& b = model.batch(i);
            if (blendPass_ && (b.blend == kBlendAlpha) != (blendPass_ == 2)) continue;
            needTexture = b.texture != 0xFFFF && model.texture(b.texture);
            break;
        }
        SpanCheck check;
        if (!checkModelSpan(base + start, words, u32(programs_[kModeStatic].uTint), needTexture, &check) ||
            check.draws != span.draws) {
            span.refused = true;
            span.words = 0;
            stats_.spanRefused = check.refusedReg ? check.refusedReg : 0x30000;
            static u32 logged = 0;
            if (logged != stats_.spanRefused) {
                logged = stats_.spanRefused;
                TT_LOG("renderer: model span refused %lx (%lu draws, %lu words)", (unsigned long)logged,
                       (unsigned long)span.draws, (unsigned long)words);
            }
        }
    }
    if (span.refused) span.draws = span.triangles = 0;
    // Replace a stale entry for this model and pass, else take a free slot; a full table or
    // arena starts over (the next frames record their working set again).
    const u32 need = span.refused ? 0 : words;
    if (need > kSpanArenaWords) return;
    Span* slot = findSpan(model);
    if (spanUsed_ + need > kSpanArenaWords || !slot || (!slot->model && spanCount_ == kSpanMaxUsed)) {
        resetSpans();
        slot = findSpan(model);
    }
    if (!slot->model) ++spanCount_;
    span.offset = spanUsed_;
    if (!span.refused) {
        memcpy(spanArena_ + spanUsed_, base + start, words * sizeof(u32));
        spanUsed_ += words;
        stats_.spanRecords++;
    }
    *slot = span;
}

void Renderer::drawModelCached(Model& model, const C3D_Mtx& world) {
    if (!model.loaded()) return;
    if (!model.absoluteIndices() || skyPass_ || onlyBatch_ >= 0 || baseTint_[0] != 1.0f || baseTint_[1] != 1.0f ||
        baseTint_[2] != 1.0f || baseTint_[3] != 1.0f) {
        drawModelDirect(model, world, nullptr, nullptr);
        return;
    }
    if (!beginDraw(model.boundsMin(), model.boundsMax(), world)) return;
    bindMode(kModeStatic);
    setModelView(world, model.posScale(), model.posOffset());
    if (programs_[kModeStatic].uUvShift >= 0 && batchState_.uploadUvShift(uvShift_)) {
        ++stats_.uniformUploads;
        C3D_FVUnifSet(GPU_VERTEX_SHADER, programs_[kModeStatic].uUvShift, uvShift_[0], uvShift_[1], 0, 0);
    }
    const Span* span = findSpan(model);
    if (span && (!span->model || span->revision != model.revision())) span = nullptr; // (re)record
    if (!span) {
        recordSpan(model);
        return;
    }
    // A copy before any real draw on this target would leave citro3d's DrawUsed flag clear, and
    // the next split would skip the framebuffer flush.
    if (!span->refused && drawnInTarget_ && copySpan(*span)) return;
    drawBatchesBound(model);
}

void Renderer::drawBatchesBound(Model& model) {
    if (batchState_.bindGeometry(model.vertices())) {
        C3D_BufInfo* buf = C3D_GetBufInfo();
        ++stats_.bufferBinds;
        BufInfo_Init(buf);
        BufInfo_Add(buf, model.vertices(), kVertexStride, 3, 0x210);
    }
    drawBatches(model, nullptr, nullptr, false);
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

void Renderer::drawMorph(Model& model, const Anim& anim, u32 frameA, u32 frameB, float blend, const C3D_Mtx& world,
                         const Tints* tints, const C3D_Tex* const* slotTex) {
    // Morph draws bind one vertex buffer per model, so they need absolute indices.
    if (!model.loaded() || !anim.loaded() || !model.absoluteIndices() || anim.numVertices() != model.numVertices()) {
        return;
    }
    float lo[3], hi[3];
    for (int i = 0; i < 3; i++) {
        lo[i] = anim.posOffset()[i] - 32767.0f * anim.posScale()[i];
        hi[i] = anim.posOffset()[i] + 32767.0f * anim.posScale()[i];
    }
    if (!beginDraw(lo, hi, world)) return;
    bindMode(kModeMorph);
    setModelView(world, anim.posScale(), anim.posOffset());
    ++stats_.uniformUploads;
    C3D_FVUnifSet(GPU_VERTEX_SHADER, programs_[kModeMorph].uBlend, blend, 0.0f, 0.0f, 0.0f);

    C3D_BufInfo* buf = C3D_GetBufInfo();
    ++stats_.bufferBinds;
    batchState_.geometryValid=false;
    BufInfo_Init(buf);
    BufInfo_Add(buf, model.vertices(), kVertexStride, 3, 0x210);
    BufInfo_Add(buf, anim.frame(frameA), kMorphStride, 1, 0x3);
    BufInfo_Add(buf, anim.frame(frameB), kMorphStride, 1, 0x4);
    drawMorphBatches(model, tints, slotTex);
}

namespace {
u64 fnv64(u64 h, const void* data, u32 bytes) {
    const u8* p = static_cast<const u8*>(data);
    for (u32 i = 0; i < bytes; ++i) h = (h ^ p[i]) * 0x100000001B3ull;
    return h;
}
} // namespace

void Renderer::resetMorphSpans() {
    if (morphSpans_)
        for (u32 i = 0; i < kMorphSlots; ++i) morphSpans_[i] = MorphSpan{};
    morphCount_ = morphUsed_ = 0;
}

// The slot of (model, key, pass, fog): its entry, or the empty slot where it would go.
Renderer::MorphSpan* Renderer::findMorphSpan(const Model& model, u64 key) {
    const u8 pass = static_cast<u8>(blendPass_);
    u32 h = static_cast<u32>(key ^ key >> 32) ^ static_cast<u32>(reinterpret_cast<uintptr_t>(&model));
    h = h * 2654435761u;
    for (u32 i = (h >> 16 ^ h) & (kMorphSlots - 1), n = 0; n < kMorphSlots; ++n, i = (i + 1) & (kMorphSlots - 1)) {
        MorphSpan& e = morphSpans_[i];
        if (!e.span.model ||
            (e.span.model == &model && e.key == key && e.span.pass == pass && e.span.fog == fogOn_))
            return &e;
    }
    return nullptr;
}

void Renderer::drawMorphBatches(Model& model, const Tints* tints, const C3D_Tex* const* slotTex) {
    if (!morphArena_ || skyPass_ || onlyBatch_ >= 0 || baseTint_[0] != 1.0f || baseTint_[1] != 1.0f ||
        baseTint_[2] != 1.0f || baseTint_[3] != 1.0f) {
        drawBatches(model, tints, slotTex, false);
        return;
    }
    // Everything the batch words depend on besides the model: tint values and the slot
    // textures' C3D_Tex contents (address, size, format, filtering, LOD), so a cache slot
    // reused for another texture is a new key.
    u64 key = 0xCBF29CE484222325ull;
    const u8 noTints = 0;
    if (tints) key = fnv64(key, tints, sizeof(Tints));
    else key = fnv64(key, &noTints, 1);
    for (u32 i = 0; i < kTexSlotCount; ++i) {
        const C3D_Tex* t = slotTex ? slotTex[i] : nullptr;
        key = fnv64(key, &t, sizeof t);
        if (t) key = fnv64(key, t, sizeof(C3D_Tex));
    }
    MorphSpan* slot = findMorphSpan(model, key);
    if (slot && slot->span.model && slot->span.revision == model.revision()) {
        const Span& span = slot->span;
        if (span.refused || !drawnInTarget_) {
            drawBatches(model, tints, slotTex, false);
            return;
        }
        // drawMorph's model view, blend and buffers go out first, then the batch words.
        C3Di_UpdateContext();
        if (span.words && !copyWords(morphArena_ + span.offset, span.words)) {
            drawBatches(model, tints, slotTex, false);
            return;
        }
        BatchState next;
        next.uvShiftValid = batchState_.uvShiftValid;
        next.uvShift[0] = batchState_.uvShift[0];
        next.uvShift[1] = batchState_.uvShift[1];
        batchState_ = next;
        stats_.drawCalls += span.draws;
        stats_.triangles += span.triangles;
        stats_.textureBinds += span.textureBinds;
        stats_.uniformUploads += span.uniformUploads;
        stats_.morphCopies++;
        return;
    }
    // Record: pending state (model view, blend, buffers) goes out before the span, and every
    // batch state is forced inside it.
    C3Di_UpdateContext();
    u32* base = nullptr;
    u32 start = 0;
    GPUCMD_GetBuffer(&base, nullptr, &start);
    const FrameStats before = stats_;
    BatchState forced;
    forced.uvShiftValid = batchState_.uvShiftValid;
    forced.uvShift[0] = batchState_.uvShift[0];
    forced.uvShift[1] = batchState_.uvShift[1];
    batchState_ = forced;
    drawBatches(model, tints, slotTex, false);
    u32* baseAfter = nullptr;
    u32 end = 0;
    GPUCMD_GetBuffer(&baseAfter, nullptr, &end);
    if (baseAfter != base || end < start || ((start | end) & 1)) return;
    const u32 words = end - start;
    Span span;
    span.model = &model;
    span.revision = model.revision();
    span.pass = static_cast<u8>(blendPass_);
    span.fog = fogOn_;
    span.draws = stats_.drawCalls - before.drawCalls;
    span.triangles = stats_.triangles - before.triangles;
    span.textureBinds = stats_.textureBinds - before.textureBinds;
    span.uniformUploads = stats_.uniformUploads - before.uniformUploads;
    span.words = words;
    if (words) {
        bool needTexture = false;
        for (u32 i = 0; i < model.numBatches(); ++i) {
            const Batch& b = model.batch(i);
            if (blendPass_ && (b.blend == kBlendAlpha) != (blendPass_ == 2)) continue;
            const C3D_Tex* tex = b.texture == 0xFFFF ? nullptr : model.texture(b.texture);
            if (slotTex && b.texSlot && b.texSlot < kTexSlotCount && slotTex[b.texSlot]) tex = slotTex[b.texSlot];
            needTexture = tex != nullptr;
            break;
        }
        SpanCheck check;
        if (!checkModelSpan(base + start, words, u32(programs_[kModeMorph].uTint), needTexture, &check, false) ||
            check.draws != span.draws) {
            span.refused = true;
            stats_.spanRefused = check.refusedReg ? check.refusedReg : 0x30000;
            static u32 logged = 0;
            if (logged != stats_.spanRefused) {
                logged = stats_.spanRefused;
                TT_LOG("renderer: morph span refused %lx (%lu draws, %lu words)", (unsigned long)logged,
                       (unsigned long)span.draws, (unsigned long)words);
            }
        }
    }
    if (span.refused) {
        span.words = 0;
        span.draws = span.triangles = 0;
    }
    const u32 need = span.words;
    if (need > kMorphArenaWords) return;
    if (morphUsed_ + need > kMorphArenaWords || !slot || (!slot->span.model && morphCount_ == kMorphMaxUsed)) {
        resetMorphSpans();
        slot = findMorphSpan(model, key);
        if (!slot) return;
    }
    if (!slot->span.model) ++morphCount_;
    span.offset = morphUsed_;
    if (need) {
        memcpy(morphArena_ + morphUsed_, base + start, need * sizeof(u32));
        morphUsed_ += need;
        stats_.morphRecords++;
    }
    slot->key = key;
    slot->span = span;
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
    if (!beginDraw(lo, hi, world)) return true;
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
    setModelView(world, scale, offset);
    static const float kWhite[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    if (batchState_.uploadTint(kWhite)) {
        ++stats_.uniformUploads;
        C3D_FVUnifSet(GPU_VERTEX_SHADER, programs_[kModeStatic].uTint, 1.0f, 1.0f, 1.0f, 1.0f);
    }
    if (batchState_.bindTexture(nullptr)) {
        C3D_TexEnv* env = C3D_GetTexEnv(0);
        C3D_TexEnvInit(env);
        C3D_TexEnvSrc(env, C3D_Both, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
        C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);
    }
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
    drawnInTarget_ = true;
    stats_.drawCalls++;
    stats_.triangles += numIndices / 3;
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_SRC_ALPHA,
                   GPU_ONE_MINUS_SRC_ALPHA);
    return true;
}

void Renderer::drawBatches(Model& model, const Tints* tints, const C3D_Tex* const* slotTex, bool perBatchBuffer) {
    const int uTint = programs_[mode_].uTint;
    const u8* vbase = static_cast<const u8*>(model.vertices());

    for (u32 i = 0; i < model.numBatches(); i++) {
        const Batch& b = model.batch(i);
        if (blendPass_ && (b.blend == kBlendAlpha) != (blendPass_ == 2)) continue;
        if (onlyBatch_ >= 0 && int(i) != onlyBatch_) continue;

        const float *color = tints && b.tint ? tints->rgba[b.tint] : baseTint_;
        if (batchState_.uploadTint(color)) {
            ++stats_.uniformUploads;
            C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, color[0], color[1], color[2], color[3]);
        }

        const C3D_Tex* tex = b.texture == 0xFFFF ? nullptr : model.texture(b.texture);
        if (slotTex && b.texSlot && b.texSlot < kTexSlotCount && slotTex[b.texSlot]) tex = slotTex[b.texSlot];
        if (batchState_.bindTexture(tex)) {
            C3D_TexEnv* env = C3D_GetTexEnv(0);
            C3D_TexEnvInit(env);
            if (tex) {
                ++stats_.textureBinds;
                C3D_TexBind(0, const_cast<C3D_Tex*>(tex));
                if (tex->fmt == GPU_A8) {
                    // Panda samples an alpha-only texture as white with alpha (sign and font
                    // lettering); the PICA returns black RGB, so take RGB from the vertex colour.
                    C3D_TexEnvSrc(env, C3D_RGB, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
                    C3D_TexEnvFunc(env, C3D_RGB, GPU_REPLACE);
                    C3D_TexEnvSrc(env, C3D_Alpha, GPU_TEXTURE0, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
                    C3D_TexEnvFunc(env, C3D_Alpha, GPU_MODULATE);
                } else {
                    C3D_TexEnvSrc(env, C3D_Both, GPU_TEXTURE0, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
                    C3D_TexEnvFunc(env, C3D_Both, GPU_MODULATE);
                }
            } else {
                C3D_TexEnvSrc(env, C3D_Both, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
                C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);
            }
        }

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

        if (perBatchBuffer) {
            C3D_BufInfo* buf = C3D_GetBufInfo();
            ++stats_.bufferBinds;
            BufInfo_Init(buf);
            BufInfo_Add(buf, vbase + b.firstVertex * kVertexStride, kVertexStride, 3, 0x210);
        }
        C3D_DrawElements(GPU_TRIANGLES, b.numIndices, C3D_UNSIGNED_SHORT, model.indices() + b.firstIndex);
        drawnInTarget_ = true;

        stats_.drawCalls++;
        stats_.triangles += b.numIndices / 3;
    }

    // Keep cached state across models. endWorld restores the citro2d boundary.
}

} // namespace tt::render
