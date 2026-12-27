// Runtime side of the TTM model format (writer: tools/pipeline/ttm.py).
#pragma once

#include <3ds.h>
#include <citro3d.h>

#include <cstdio>

#include "render/batch_bounds.h"

namespace tt::render {

// Tint slots baked by tools/pipeline/bake_toon.py.
enum TintSlot : u8 {
    kTintNone = 0,
    kTintHead,
    kTintArm,
    kTintGlove,
    kTintLeg,
    kTintShirt,
    kTintSleeve,
    kTintBottom,
    kTintCount
};

// Texture slots (ttm batch entry texSlot): which per-draw texture replaces a batch's own
// texture. Mirrors tt::world::TexSlot (toon_dna.h) and bake_toon.py TEX_SLOT_*.
// 4: a skelecog's department tie (world/suits.*). 5..8: toon eyelids (world/toon_avatar.*):
// the eye texture, then the pupils, open lashes and closed lashes (bound to a clear texture
// while the eyelid state hides them).
constexpr u32 kTexSlotCount = 9;

enum BlendMode : u8 { kBlendOpaque = 0, kBlendAlphaTest = 1, kBlendAlpha = 2 };

// PICA200 has no anisotropic filtering. Ground textures the source draws at anisotropic_degree
// > 1 (the hood ground set) sample one mip finer instead (batch flags bit1, street_atlas.py).
constexpr float kAnisoLodBias = -1.0f;

struct ModelHeader {
    char magic[4];
    u16 version;
    u16 flags;
    u16 numTextures;
    u16 numBatches;
    u32 numVertices;
    u32 numIndices;
    float posScale[3];
    float posOffset[3];
    u32 texTableOffset;
    u32 batchTableOffset;
    u32 vertexOffset;
    u32 indexOffset;
    u32 reserved;
};
static_assert(sizeof(ModelHeader) == 64, "must match ttm.py header");

struct Batch {
    u16 texture; // 0xFFFF = untextured
    u8 blend;
    u8 flags; // bit0: two-sided; bit1: the source asked for anisotropic filtering (kAnisoLodBias)
    u8 tint;
    u8 layer;
    u8 texSlot; // 0 = own texture; 1 shirt/blazer, 2 sleeve, 3 bottom/legs, 4 tie, 5..8 eyelids (Renderer slotTex override). Older files: 0.
    u8 pad;
    u32 firstVertex;
    u32 numVertices;
    u32 firstIndex;
    u32 numIndices;
};
static_assert(sizeof(Batch) == 24, "must match ttm.py batch entry");

// Texture table entry of .ttm files, also used by .ttx texture packs (tools/pipeline/ttm.py).
struct TexEntry {
    u16 width;
    u16 height;
    u8 format;
    u8 mipLevels;
    u8 wrapS;
    u8 wrapT;
    u32 dataOffset; // from the start of the file
    u32 dataSize;
    char name[32];
};
static_assert(sizeof(TexEntry) == 48, "must match ttm.py texture entry");

// Creates `tex` in linear memory and reads its pre-tiled data from `f` (filters and wrap
// set). On failure `tex` is left deleted/zeroed.
bool loadTexture(FILE* f, const TexEntry& e, C3D_Tex* tex);

struct Tints {
    float rgba[kTintCount][4];
    void setAll(float r, float g, float b);
};

class Model {
public:
    Model() = default;
    ~Model();
    Model(const Model&) = delete;
    Model& operator=(const Model&) = delete;

    // Loads from a path ("romfs:/baked/x.ttm" or "sdmc:/..."). Vertex/index/texture
    // data is read straight into linear memory; only the small tables use the heap.
    bool load(const char* path);
    // Loads a TTM embedded at byte `base` of an open file (e.g. a .tz chunk). Leaves the
    // file open; `label` is used in log messages. `pool` is the open textures.ttp that a
    // pooled (v2) model reads its texture data from; v2 models fail without it.
    bool loadFrom(FILE* f, u32 base, const char* label = nullptr, FILE* pool = nullptr);
    void unload();
    bool loaded() const { return vertices_ != nullptr; }
    // Exchanges contents (no GPU work): lets a loader thread fill a staging model that
    // the main thread then swaps in.
    void swap(Model& other);

    // Dequantization: world = q * posScale + posOffset.
    const float* posScale() const { return posScale_; }
    const float* posOffset() const { return posOffset_; }
    const float* boundsMin() const { return boundsMin_; }
    const float* boundsMax() const { return boundsMax_; }

    u32 numBatches() const { return numBatches_; }
    const Batch& batch(u32 i) const { return batches_[i]; }
    void makeTwoSided() {
        for (u32 i = 0; i < numBatches_; ++i) batches_[i].flags |= 1;
    }
    // At publication, for standalone decals from packs with no authored bias.
    void ensureDecalLayer() {
        for (u32 i = 0; i < numBatches_; ++i)
            if (!batches_[i].layer) batches_[i].layer = 1;
    }
    const BatchBounds* batchBounds() const { return boundsData(); }
    // At load time only, before the first draw. The vertex and index buffers
    // stay intact, since each remaining draw has its own explicit offsets.
    template<class Match>
    void discardBatchIf(Match match) {
        for (u32 i = 0; i < numBatches_; ++i) {
            if (!match(*this, batches_[i])) continue;
            --numBatches_;
            auto* bounds = boundsData();
            for (; i < numBatches_; ++i) {
                batches_[i] = batches_[i + 1];
                if (bounds) bounds[i] = bounds[i + 1];
            }
            return;
        }
    }
    C3D_Tex* texture(u16 i) { return i < numTextures_ ? &textures_[i] : nullptr; }
    const void* vertices() const { return vertices_; }
    const u16* indices() const { return indices_; }
    u32 numTriangles() const { return numIndices_ / 3; }
    u32 numVertices() const { return numVertices_; }

    u32 linearBytes() const { return linearBytes_; }
    // True when indices index the whole vertex array. Bake-time header flags bit0
    // already stored them that way; otherwise load rebases batch-relative indices.
    bool absoluteIndices() const { return absoluteIndices_; }

    // Old 3DS sign chunks: bias mipmap selection of the DNA sign-letter textures
    // (MickeyFont's palette_2tmlc) toward the sharper tier New 3DS gets. The chunk's
    // other textures keep their mips: biased, Toon Hall's plaza tiles aliased on Old only.
    void setSignLodBias(float bias);
    // Applies kAnisoLodBias to the textures of batches with flags bit1 (done by both loads).
    void applyAnisoLodBias();

    // Street Cog buildings (world/cog_buildings.*): omit triangles accepted by `hide`
    // after restoring any previous mask. Keep each batch in original order. The test
    // gets the three corners in model space. A call with the revision already applied
    // does nothing; revision 0 with no test restores the model. Main thread only, before
    // the frame's draws of this model are submitted. The originals are kept on the heap.
    using HideTest = bool (*)(void* user, const float* a, const float* b, const float* c);
    // Optional broad phase for a batch or subrange. A null bound means
    // use the complete test. Skip only when the callback returns false.
    using HideBatch = bool (*)(void* user, const BatchBounds* bounds);
    // A failed backup leaves the original mesh and revision available for retry.
    bool setHidden(u32 revision, HideTest hide, void* user, HideBatch prepare = nullptr);
    u32 hiddenRevision() const { return hideRevision_; }

private:
    u16 numTextures_ = 0;
    u16 numBatches_ = 0;
    u32 numVertices_ = 0;
    u32 numIndices_ = 0;
    float posScale_[3] = {};
    float posOffset_[3] = {};
    float boundsMin_[3] = {};
    float boundsMax_[3] = {};
    C3D_Tex* textures_ = nullptr;
    Batch* batches_ = nullptr;
    void* vertices_ = nullptr;
    u16* indices_ = nullptr;
    u32 linearBytes_ = 0;
    bool absoluteIndices_ = false;
    // Optional bounds follow the original batch table in the same allocation.
    // Its capacity stays fixed even if discardBatchIf removes a draw.
    u16 boundsAt_ = 0;
    BatchBounds* boundsData() const {
        return boundsAt_ ? reinterpret_cast<BatchBounds*>(batches_ + boundsAt_) : nullptr;
    }
    u32 signFonts_ = 0; // bit i: texture i is a sign-letter font (first 32 textures)
    u32 hideRevision_ = 0;
    u32* hideSaved_ = nullptr; // original batch counts followed by the original u16 indices
    u32 hideCount_ = 0;

    friend class ModelStaging;
};

// File bytes for one embedded TTM. A worker thread may read(); only the main thread
// calls pump(), which uploads GPU resources in time slices. Model::loadFrom stays the
// one-shot path (same signature callers already use).
class ModelStaging {
public:
    enum class Result : u8 { Pending, Complete, Error };

    ModelStaging() = default;
    ~ModelStaging();
    ModelStaging(const ModelStaging&) = delete;
    ModelStaging& operator=(const ModelStaging&) = delete;

    void reset();
    // Heap only: no linearAlloc and no C3D. `pool` is the textures.ttp a v2 model reads.
    // In a zone, only bytes inside this chunk belong to its contiguous read.
    bool read(FILE* f, u32 base, u32 chunkBytes, FILE* pool = nullptr, bool computeBounds = false);
    void restoreLegacyGround(u32 branch);
    bool pending() const { return stage_ != Stage::Empty && stage_ != Stage::Done; }
    // Uploads into `dst` until `budgetUs` microseconds have been spent or the model is
    // finished. One step may run past the budget; the next call stops first if it is used up.
    Result pump(Model& dst, u32 budgetUs);

private:
    enum class Stage : u8 { Empty, Copy, Rebase, Flush, Textures, Done };
    Stage stage_ = Stage::Empty;
    u16 version_ = 0;
    u16 numTextures_ = 0;
    u16 numBatches_ = 0;
    u32 numVertices_ = 0;
    u32 numIndices_ = 0;
    float posScale_[3] = {};
    float posOffset_[3] = {};
    Batch* batches_ = nullptr;
    TexEntry* tex_ = nullptr;
    u8* verts_ = nullptr;
    u16* indices_ = nullptr;
    u8* texBytes_ = nullptr;
    u32* texOff_ = nullptr; // byte offset of each texture in texBytes_
    u32 vertBytes_ = 0;
    u32 indexBytes_ = 0;
    u32 copiedV_ = 0;
    u32 copiedI_ = 0;
    u32 flushedV_ = 0;
    u32 flushedI_ = 0;
    u16 rebased_ = 0;
    u32 rebasedAt_ = 0; // indices of batches_[rebased_] already rewritten
    u16 texDone_ = 0;
    u32 texFilled_ = 0; // bytes of the current texture already copied
    bool texReady_ = false; // C3D_Tex for texDone_ is allocated
    bool rebaseOk_ = true;
    bool absolute_ = false; // header flags bit 0: indices already address the whole vertex array
    bool hasBounds_ = false;
};

} // namespace tt::render
