// Top-screen world renderer (citro3d). Owns the world shader, render targets and
// per-frame draw statistics. The bottom screen is drawn by ui:: with citro2d.
#pragma once

#include <3ds.h>
#include <citro3d.h>

#include "render/anim.h"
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
    u32 replayWords = 0;   // command words the right eye copied from the left (replayLeftEye)
    u32 replayRefused = 0; // why it drew instead: 1 span split or not open, 2 alignment, 3 buffer
                           // full, 4 overlap, 0x10000 | register for a refused command
    u32 spanCopies = 0;    // static model passes copied from a recorded span (drawModelCached)
    u32 spanRecords = 0;   // static model passes recorded
    u32 spanRefused = 0;   // last refused recording (SpanCheck::refusedReg), sticky in a frame
    u32 morphCopies = 0;   // morph part passes copied from a recorded span (drawMorph)
    u32 morphRecords = 0;  // morph part passes recorded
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
    // -1/+1 = left/right eye with interocular distance `iod` (stereo is opt-in).
    void beginWorld(C3D_RenderTarget* target, const C3D_FVec& eye, const C3D_FVec& lookAt, float iod,
                    int eyeSign);
    const C3D_FVec& eye() const { return eye_; } // camera position of the current world pass (billboards)
    // Right eye only, straight after its beginWorld: append the left eye's world commands with
    // the right projection (render/stereo_replay.h) instead of drawing the scene again. The
    // caller skips its draws when this returns true. False (draw normally) when the left pass
    // cannot be replayed: a command list split or a framebuffer bind inside it, or too little
    // command buffer left. The left pass culls against both eyes' frusta, so it holds every
    // model either eye sees, and it is closed by this eye's beginWorld in the world state that
    // beginWorld sets, so citro3d's cached state matches the GPU after the copy.
    bool replayLeftEye();
    // slotTex (optional, kTexSlotCount entries): per-draw textures for batches whose
    // texSlot is non-zero (toon clothing). A null entry keeps the batch's own texture.
    // Without tints or slot textures this is drawModelCached (Cog heads, battle props,
    // shadows and other untinted models copy their recorded batch commands too).
    void drawModel(Model& model, const C3D_Mtx& world, const Tints* tints = nullptr,
                   const C3D_Tex* const* slotTex = nullptr);
    // Zone chunks and every untinted drawModel: drawModel without tints, slot textures or a base tint, whose batch
    // commands are recorded the first time and copied on later frames (render/cmd_span.h) while
    // the model's revision, the blend pass and the fog mode stay the same.
    void drawModelCached(Model& model, const C3D_Mtx& world);
    // Vertex-animated part: blends anim frames a and b (weight `blend` on b).
    // The current frame's view frustum test (world-space sphere).
    bool inView(const C3D_FVec& center, float radius) const { return sphereVisible(center, radius); }
    void drawMorph(Model& model, const Anim& anim, u32 frameA, u32 frameB, float blend, const C3D_Mtx& world,
                   const Tints* tints = nullptr, const C3D_Tex* const* slotTex = nullptr);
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
    // Draw only batch `i` of the next drawModel calls (-1: all). Flipbook props such as the
    // Cog-death explosion keep one card per frame; set back to -1 after the draw.
    void setOnlyBatch(int i) { onlyBatch_ = i; }
    // Colour multiplier for batches without a tint slot (default white). Used e.g. to draw
    // the drop shadow card black and translucent.
    void setBaseTint(float r, float g, float b, float a) {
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

    const FrameStats& stats() const { return stats_; }
    void resetStats() { stats_ = FrameStats{}; }

    // Closest the near plane may sit. Any closer and triangles that pass the lens
    // shatter: the PICA200 clipper drops or explodes polygons that cross the near
    // plane, and w near 0 blows up perspective-correct depth. Do not lower this.
    // Raising it clips the toon (hidden only inside 2.5 units) unless the follow
    // camera's clearance grows with it. Both stereo eyes use this same distance
    // (Mtx_PerspStereoTilt); the eye shift is a projection skew, not a second near.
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
    bool beginDraw(const float* boundsMin, const float* boundsMax, const C3D_Mtx& world);
    void setModelView(const C3D_Mtx& world, const float* posScale, const float* posOffset);
    void drawBatches(Model& model, const Tints* tints, const C3D_Tex* const* slotTex, bool perBatchBuffer);
    bool sphereVisible(const C3D_FVec& center, float radius) const;
    // beginWorld's pipeline state: fog, depth, blend, cull, depth map and the static program.
    void applyWorldState();
    // drawModel batch by batch (tints, slot textures, or a model a span cannot cover).
    void drawModelDirect(Model& model, const C3D_Mtx& world, const Tints* tints, const C3D_Tex* const* slotTex);
    // Ends the left eye's recorded span (stereo): canonical state, flushed, then the offset.
    void closeRecording();
    // drawModelCached's recorded spans: words in one heap arena, entries keyed by model address,
    // revision, blend pass and fog. Both are reset together when either fills.
    struct Span {
        const Model* model = nullptr;
        u32 revision = 0;
        u32 offset = 0, words = 0;
        u32 draws = 0, triangles = 0, textureBinds = 0, uniformUploads = 0;
        u32 bufferBinds = 0;
        u8 pass = 0;
        bool fog = false;
        bool refused = false; // checkModelSpan said no: this model and pass draw batch by batch
    };
    // Open addressing on (model, pass, fog); at most kSpanMaxUsed slots are taken.
    static constexpr u32 kSpanSlots = 512;
    static constexpr u32 kSpanMaxUsed = 384;
    static constexpr u32 kSpanArenaWords = 48 * 1024; // 192 KiB
    u32 spanHash(const Model& model) const;
    Span* findSpan(const Model& model);
    void resetSpans();
    bool copySpan(const Span& span);
    void recordSpan(Model& model);
    void drawBatchesBound(Model& model); // drawModel's tail: geometry, then every batch
    // drawMorph's recorded spans (Toon, Cog and animated prop parts): the batch words only, as
    // drawMorph's model view, blend and buffers are flushed before the copy. Keyed by model,
    // revision, pass, fog and a 64-bit hash of the tints and of every slot texture's C3D_Tex.
    // Own heap table and arena, so key churn here (an animated tint) never resets zone spans.
    struct MorphSpan {
        u64 key = 0;
        Span span;
    };
    static constexpr u32 kMorphSlots = 256;
    static constexpr u32 kMorphMaxUsed = 160;
    static constexpr u32 kMorphArenaWords = 16 * 1024; // 64 KiB
    MorphSpan* findMorphSpan(const Model& model, u64 key);
    void resetMorphSpans();
    void drawMorphBatches(Model& model, const Tints* tints, const C3D_Tex* const* slotTex);
    bool copyWords(const u32* words, u32 count);
    MorphSpan* morphSpans_ = nullptr; // kMorphSlots entries
    u32 morphCount_ = 0;
    u32* morphArena_ = nullptr;
    u32 morphUsed_ = 0;
    Span spans_[kSpanSlots];
    u32 spanCount_ = 0;
    u32* spanArena_ = nullptr;
    u32 spanUsed_ = 0;
    bool drawnInTarget_ = false; // a C3D_DrawElements since the target was bound (citro3d's DrawUsed)
    struct Recording {
        u32* base = nullptr; // gpuCmdBuf when the span opened; a split moves it
        u32 start = 0, end = 0;
        bool open = false, valid = false;
        FrameStats statsStart{}, statsEnd{};
    };

    float baseTint_[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    int onlyBatch_ = -1;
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
    u8* scratch_ = nullptr; // drawAdditive ring (linear memory)
    u32 scratchUsed_ = 0;
    Program programs_[kModeCount];
    int mode_ = kModeNone;

    C3D_RenderTarget* topLeft_ = nullptr;
    C3D_RenderTarget* topRight_ = nullptr;

    C3D_Mtx projection_{};
    C3D_Mtx view_{};
    C3D_FVec eye_{};
    C3D_FVec frustum_[6]{}; // world-space planes (xyz normal, w distance), inside >= 0
    C3D_FVec otherFrustum_[6]{}; // stereo: the other eye's planes; a sphere in either is drawn
    bool stereoCull_ = false;
    bool replayable_ = false; // both programs keep the projection at kReplayProjectionReg
    Recording recording_{};
    FrameStats stats_{};
    BatchState batchState_{};
};

} // namespace tt::render
