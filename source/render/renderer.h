// Top-screen world renderer (citro3d). Owns the world shader, render targets and
// per-frame draw statistics. The bottom screen is drawn by ui:: with citro2d.
#pragma once

#include <3ds.h>
#include <citro3d.h>

#include "render/anim.h"
#include "render/batch_visibility.h"
#include "render/placed_bounds.h"
#include "render/hot_paths.h"
#include "render/model.h"
#include "render/quality.h"

namespace tt::render {

struct FrameStats {
    u32 uniformUploads = 0; // API uploads, including matrices
    u32 textureBinds = 0;
    u32 bufferBinds = 0;
    u32 drawCalls = 0;
    u32 triangles = 0;
    u32 modelsDrawn = 0;
    u32 modelsCulled = 0;
    u32 modelsSkipped = 0; // dropped because the GPU command buffer was nearly full
};

class Renderer {
public:
    bool init();
    // Point the screens back at the game targets (the loading screen borrows them during boot).
    void linkOutputs(C3D_RenderTarget* bottom);
    void shutdown();

    C3D_RenderTarget* topLeft() const { return topLeft_; }
    C3D_RenderTarget* topRight() const { return topRight_; }

    // Clears and binds a top-screen target and the world pipeline. eye: 0 = mono,
    // -1/+1 = left/right eye with the console's depth slider in [0, 1].
    void beginWorld(C3D_RenderTarget* target, const C3D_FVec& eye, const C3D_FVec& lookAt, float slider,
                    int eyeSign);
    const C3D_FVec& eye() const { return eye_; } // camera position of the current world pass (billboards)
    // slotTex (optional, kTexSlotCount entries): per-draw textures for batches whose
    // texSlot is non-zero (toon clothing). A null entry keeps the batch's own texture.
    // Only an untransformed zone mesh may pass world-space batch bounds.
    void drawModel(Model& model, const C3D_Mtx& world, const Tints* tints = nullptr,
                   const C3D_Tex* const* slotTex = nullptr, const BatchBounds* bounds = nullptr);
    // Street replacements can extend beyond the original camera solids.
    // Reserve all crossing geometry for both eyes before masking the street.
    void beginExteriorPlan();
    bool endExteriorPlan();
    void drawExterior(Model& model, const C3D_Mtx& world);
    // The current frame's view frustum test (world-space sphere).
    bool inView(const C3D_FVec& center, float radius) const { return sphereVisible(center, radius); }
    bool inView(const BatchBounds& world) const {
        return batchVisible(world, frustum_) || (planning_ && batchVisible(world, otherEye_));
    }
    bool inDetailRange(const BatchBounds& world) const {
        const auto& q = activeQuality();
        return !q.fast || !fogOn_ || !(fogEnd_ <= q.drawDistance) ||
               !beyondDetail(world, frustum_[kNearPlane], q.drawDistance);
    }
    // Vertex-animated part: blends anim frames a and b (weight `blend` on b).
    // sharedPose hints that other actors may reuse this exact buffer triple.
    void drawMorph(Model& model, const Anim& anim, u32 frameA, u32 frameB, float blend, const C3D_Mtx& world,
                   const Tints* tints = nullptr, const C3D_Tex* const* slotTex = nullptr, bool sharedPose = false);
    // Sky dome (Hood.sky: background bin, no depth test or write). Call first in the world
    // pass. fogged = false draws it without fog (Hood.load setFogOff); Donald's Dock fogs
    // its sky with the white / underwater fog (DDHood.setWhiteFog), so pass true there.
    void drawSky(Model& model, const C3D_Mtx& world, bool fogged);
    // Untextured triangles built this frame, blended additively with no depth write (Panda
    // ColorBlendAttrib MAdd + setDepthWrite(False): the Cog HQ laser field and security
    // camera beams). xyz are in `world`'s space; rgba is per vertex. The data is copied into a
    // linear scratch ring reset by the next mono / left-eye beginWorld (frames start with
    // C3D_FRAME_SYNCDRAW, so the GPU is done with it). False when the ring is full.
    bool drawAdditive(const C3D_Mtx& world, const float (*xyz)[3], const u8 (*rgba)[4], u32 numVertices,
                      const u16* indices, u32 numIndices, bool twoSided);
    // Draw consecutive batches beginning at i (-1: all). Flipbooks select
    // one frame. A sign selects the background and lettering together.
    void setOnlyBatch(int i, u32 count = 1) { onlyBatch_ = i; batchCount_ = count; }
    // Colour multiplier for batches without a tint slot (default white). Used e.g. to draw
    // the drop shadow card black and translucent.
    void setBaseTint(float r, float g, float b, float a) {
        batchState_.baseTintActive = false;
        baseTint_[0] = r;
        baseTint_[1] = g;
        baseTint_[2] = b;
        baseTint_[3] = a;
    }
    // 0 draws every batch. 1 skips alpha-blended batches, 2 draws only those: a caller
    // whose models overlap (zone chunks) draws all opaque first, so a blended decal
    // (no depth write) is not painted over by a later model's opaque surface.
    void setBlendPass(int pass) { blendPass_ = pass; }
    // Added to the texture coordinates of static models (scrolling water); reset to 0 after use.
    void setUvShift(float u, float v) {
        uvShift_[0] = u;
        uvShift_[1] = v;
    }
    // Restores GPU state citro2d's C2D_Prepare does not reset (alpha test, depth map, fog).
    void endWorld();
    // Linear distance fog for the world pass (Panda Fog.setLinearRange(start, end), colour
    // 0..1); the sky clear takes the fog colour too, as upstream fogs the sky. Applied from the
    // next beginWorld until clearFog.
    // Clear colour where no geometry covers the screen (sky blue outdoors, the default
    // grey indoors); fog replaces it with the fog colour.
    void setBackground(u32 rgba8) { background_ = rgba8; }
    void setFog(float r, float g, float b, float start, float end);
    void clearFog() { fogOn_ = false; }
    void applyPlaceFog(const float horizon[3], bool indoors, bool waterFog) {
        const auto& q = activeQuality();
        if (indoors) clearFog();
        else if (!waterFog) {
            if (fogDisabled(q)) clearFog();
            else setFog(horizon[0], horizon[1], horizon[2], q.fogStart, q.fogEnd);
        }
    }

    const FrameStats& stats() const { return stats_; }
    void resetStats() { stats_ = FrameStats{}; }

    // Closest the near plane may sit. Any closer and triangles that pass the lens
    // shatter: the PICA200 clipper drops or explodes polygons that cross the near
    // plane, and w near 0 blows up perspective-correct depth. Do not lower this.
    // Raising it clips the toon (hidden only inside 2.5 units) unless the follow
    // camera's clearance grows with it. Both stereo eyes use this same distance
    // with a horizontal projection shift (render/stereo.h).
    static constexpr float kNear = 1.0f;
    static constexpr float kFar = 300.0f;
    // kTopFovYDeg (render/quality.h); the wider top screen shows a little more at the sides
    // (as MakeAToon's room).
    static constexpr float kFovYDeg = kTopFovYDeg;
    // Far plane of the world pass (Panda base.camLens.setFar). Minigames raise it, as upstream
    // does (DistributedCannonGame FAR_PLANE_DIST = 600 * WORLD_SCALE). Zero restores the active
    // quality profile (render/quality.h), which is past the fog so the sky is not a clip edge.
    // Takes effect from the next beginWorld. Rebuilds the fog LUT when fog is on.
    void setFarPlane(float far);
    float farPlane() const { return farPlane_; }
    const C3D_FVec& horizontalProjection() const { return projection_.r[1]; }
    bool fogEnabled() const { return fogOn_; }
    // Vertical field of view of the world pass in degrees (Panda base.camLens.setFov, e.g.
    // MakeAToonCameraFov). Zero restores kFovYDeg. Takes effect from the next beginWorld.
    void setFovY(float degrees) { fovYDeg_ = degrees > 0.0f ? degrees : kFovYDeg; }
    float fovY() const { return fovYDeg_; }

private:
    enum Mode : int { kModeStatic = 0, kModeMorph = 1, kModeCount = 2, kModeNone = -1 };
    struct Program {
        DVLB_s* dvlb = nullptr;
        shaderProgram_s program{};
        int uProjection = -1, uModelView = -1, uTint = -1, uBlend = -1, uUvShift = -1;
    };

    static bool loadProgram(const u8* shbin, u32 size, Program* out);
    void bindMode(Mode mode);
    // Culls with a bounding sphere; `world` may contain a uniform scale <= 1 (toon body
    // scale), which only makes the sphere conservative.
    // A null world is the identity, verified once for an unplaced zone mesh.
    bool beginDraw(const float* boundsMin, const float* boundsMax, const C3D_Mtx* world);
    void setModelView(const C3D_Mtx* world, const float* posScale, const float* posOffset);
    struct BatchRange {
        u32 first, end;
        const BatchBounds* bounds = nullptr;
        const C3D_Mtx* clip = nullptr;
    };
    void drawStatic(Model& model, const C3D_Mtx& world, const Tints* tints, const C3D_Tex* const* slotTex,
                    const BatchBounds* bounds, const C3D_Mtx* clip);
    struct ClipBatch;
    const ClipBatch* prepareClip(const Model& model, const Batch& batch, const C3D_Mtx& q);
    void drawClipped(const Model& model, const Batch& batch, const C3D_Mtx& q);
    BatchRange batchRange(const Model& model) const;
    void drawBatches(Model& model, BatchRange range, const Tints* tints, const C3D_Tex* const* slotTex, bool perBatchBuffer);
    void bindMorphBuffers(const void* vertices, const void* a, const void* b, bool sharedPose);
    void bindTexture(const C3D_Tex* tex);
    bool sphereVisible(const C3D_FVec& center, float radius) const;

    float baseTint_[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    int onlyBatch_ = -1;
    u32 batchCount_ = 1;
    int blendPass_ = 0; // setBlendPass
    bool skyPass_ = false; // drawSky: batches skip the depth test and write colour only
    u32 background_ = 0x6AB0D9FF; // RGBA8 clear colour without fog (setBackground)
    bool fogOn_ = false;
    float uvShift_[2] = {};
    u32 fogColor_ = 0;      // 0x00BBGGRR (GPUREG_FOG_COLOR)
    u32 fogClear_ = 0;      // the same colour as an RGBA8 clear value
    float fogStart_ = 0.0f, fogEnd_ = 0.0f, fogFar_ = 0.0f;
    float fogRgb_[3] = {};
    float farPlane_ = kFar;
    float fovYDeg_ = kFovYDeg;
    C3D_FogLut fogLut_{};
    u8* scratch_ = nullptr; // additive and clipped vertex ring (linear memory)
    u32 scratchUsed_ = 0;
    // Clipping precedes the stereo projection shift. Both eyes may read
    // the same immutable run, even if the visibility lists differ.
    struct ClipBatch {
        const Batch* batch;
        C3D_Mtx placement;
        C3D_FVec plane;
        unsigned first, end;
    };
    struct ClipRun {
        const u16* indices; // null for generated triangles
        const void* vertices;
        u32 count;
    };
    ClipBatch clipBatches_[96];
    ClipRun clipRuns_[512];
    unsigned numClipped_ = 0, numRuns_ = 0;
    u32 planStart_ = 0;
    bool planning_ = false, planFailed_ = false;
    C3D_FVec otherEye_[6]{};
    Program programs_[2 * kModeCount];
    C3D_AttrInfo layouts_[kModeCount]{};
    bool combined_ = false;
    const Program& program(int mode) const { return programs_[mode + (combined_ ? kModeCount : 0)]; }
    int mode_ = kModeNone;

    C3D_RenderTarget* topLeft_ = nullptr;
    C3D_RenderTarget* topRight_ = nullptr;

    C3D_Mtx projection_{};
    C3D_Mtx modelBasis_{}; // view, or projection * view with the fast shaders
    C3D_FVec eye_{};
    static constexpr int kNearPlane = 5;
    C3D_FVec frustum_[6]{}; // world-space planes (xyz normal, w distance), inside >= 0
    FrameStats stats_{};
    BatchState batchState_{};
    // One resident pose (legs, torso, head). The descriptors contain
    // addresses and strides only, never vertex data or draw commands.
    struct MorphLayout {
        const void *vertices, *a, *b;
        C3D_BufInfo buffers;
    };
    static constexpr unsigned kMorphLayouts = 3;
    MorphLayout morphLayouts_[kMorphLayouts]{};
    unsigned nextMorphLayout_ = 0;
    enum class TexEnv : u8 { Unknown, Solid, Alpha, Color };
    TexEnv texEnv_ = TexEnv::Unknown;
    bool morphBlendValid_ = false;
    float morphBlend_ = 0;
};

} // namespace tt::render
