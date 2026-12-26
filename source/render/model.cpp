#include "render/model.h"
#include "render/toon_eye_slots.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

#include "core/load_profile.h"
#include "core/log.h"
#include "core/memory.h"
#include "render/legacy_ground.h"

namespace tt::render {

namespace {

constexpr u16 kVersion = 1;
// v2: identical layout, but texture data lives in the directory's shared pool file
// (textures.ttp, tools/pipeline/ttm_pool.py) and dataOffset is an offset into that file.
constexpr u16 kPooledVersion = 2;
constexpr u32 kVertexSize = 16;

struct Header {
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
static_assert(sizeof(Header) == 64, "must match ttm.py header");


// DNA sign letters are decals on MickeyFont's palette (zone.cpp signFontName).
bool signFontTexture(const TexEntry& e) {
    char name[sizeof(e.name) + 1];
    memcpy(name, e.name, sizeof(e.name));
    name[sizeof(e.name)] = 0;
    return strstr(name, "palette_2tmlc") != nullptr;
}

bool geometryFits(const Header& h) {
    return h.numVertices <= mem::kLinearBudget / kVertexSize &&
           h.numIndices <= (mem::kLinearBudget - h.numVertices * kVertexSize) / sizeof(u16);
}

bool readAt(FILE* f, u32 offset, void* dst, u32 size) {
    return fseek(f, offset, SEEK_SET) == 0 && fread(dst, 1, size, f) == size;
}

// Project just the referenced vertices. The worker uses the complete batch.
// A large street batch can also be narrowed to a run of nearby triangles
// when applying a new Cog building ownership revision.
bool measureRange(BatchBounds& out, const s16* vertices, const u16* indices, u32 count,
                  u32 indexBase, u32 numVertices, const float* scale, const float* offset) {
    int lo[3] = {32767, 32767, 32767}, hi[3] = {-32768, -32768, -32768};
    for (u32 j = 0; j < count; ++j) {
        const u32 local = u32(indices[j]) - indexBase;
        if (local >= numVertices) return false;
        const auto* q = vertices + local * (kVertexSize / sizeof(s16));
        for (int k = 0; k < 3; ++k) {
            if (q[k] < lo[k]) lo[k] = q[k];
            if (q[k] > hi[k]) hi[k] = q[k];
        }
    }
    for (int k = 0; k < 3; ++k) {
        const float s = scale[k], t = offset[k];
        if (!(s > 0)) return false;
        // Leave room for rounding the folded model-view on the PICA.
        const float pad = (1.0f + std::fabs(t) + 32768.0f * s) * 0.0001f;
        out.lo[k] = t + lo[k] * s - pad;
        out.hi[k] = t + hi[k] * s + pad;
        if (!std::isfinite(out.lo[k]) || !std::isfinite(out.hi[k])) return false;
    }
    return true;
}

// Run once on the worker before relative indices are rebased. Hiding and
// restoring triangles cannot escape the original box.
bool measureBatches(const Header& h, Batch* batches, const u8* vertices, const u16* indices) {
    static_assert(sizeof(Batch) % alignof(BatchBounds) == 0);
    auto* boxes = reinterpret_cast<BatchBounds*>(batches + h.numBatches);
    const bool absolute = (h.flags & 1) != 0;
    if ((absolute && h.numVertices > 0x10000) || h.numVertices > UINT32_MAX / kVertexSize ||
        h.numIndices > UINT32_MAX / sizeof(u16)) return false;
    u32 end = 0;
    for (u16 i = 0; i < h.numBatches; ++i) {
        const Batch& b = batches[i];
        if (!b.numIndices || b.firstIndex < end || b.firstIndex > h.numIndices ||
            b.numIndices > h.numIndices - b.firstIndex || b.firstVertex > h.numVertices ||
            b.numVertices > h.numVertices - b.firstVertex) return false;
        end = b.firstIndex + b.numIndices;
        const auto* first = reinterpret_cast<const s16*>(vertices + b.firstVertex * kVertexSize);
        if (!measureRange(boxes[i], first, indices + b.firstIndex, b.numIndices,
                          absolute ? b.firstVertex : 0, b.numVertices, h.posScale, h.posOffset)) return false;
    }
    return true;
}

} // namespace

bool loadTexture(FILE* f, const TexEntry& e, C3D_Tex* tex) {
    C3D_TexInitParams p{};
    p.width = e.width;
    p.height = e.height;
    p.maxLevel = e.mipLevels ? e.mipLevels - 1 : 0;
    p.format = static_cast<GPU_TEXCOLOR>(e.format);
    p.type = GPU_TEX_2D;
    p.onVram = false;
    bool inited;
    {
        mem::LinearGuard g;
        inited = C3D_TexInitWithParams(tex, nullptr, p);
    }
    if (!inited) {
        TT_LOG("texture: out of linear memory for %.32s", e.name);
        *tex = C3D_Tex{};
        return false;
    }
    const u32 total = C3D_TexCalcTotalSize(tex->size, tex->maxLevel);
    if (total != e.dataSize || !readAt(f, e.dataOffset, tex->data, total)) {
        TT_LOG("texture: %.32s size mismatch or short read (%lu != %lu)", e.name, (unsigned long)total,
               (unsigned long)e.dataSize);
        {
            mem::LinearGuard g;
            C3D_TexDelete(tex);
        }
        *tex = C3D_Tex{};
        return false;
    }
    C3D_TexFlush(tex);
    C3D_TexSetFilter(tex, GPU_LINEAR, GPU_LINEAR);
    if (tex->maxLevel > 0) C3D_TexSetFilterMipmap(tex, GPU_LINEAR);
    C3D_TexSetWrap(tex, static_cast<GPU_TEXTURE_WRAP_PARAM>(e.wrapS), static_cast<GPU_TEXTURE_WRAP_PARAM>(e.wrapT));
    return true;
}

void Tints::setAll(float r, float g, float b) {
    for (auto& t : rgba) {
        t[0] = r;
        t[1] = g;
        t[2] = b;
        t[3] = 1.0f;
    }
}

Model::~Model() { unload(); }

void Model::unload() {
    mem::LinearGuard g;
    if (textures_) {
        for (u16 i = 0; i < numTextures_; i++) {
            if (textures_[i].data) C3D_TexDelete(&textures_[i]);
        }
        free(textures_);
    }
    free(batches_);
    if (vertices_) linearFree(vertices_);
    if (indices_) linearFree(indices_);
    textures_ = nullptr;
    batches_ = nullptr;
    boundsAt_ = 0;
    vertices_ = nullptr;
    indices_ = nullptr;
    numTextures_ = numBatches_ = 0;
    numVertices_ = numIndices_ = 0;
    linearBytes_ = 0;
    absoluteIndices_ = false;
    signFonts_ = 0;
    free(hideSaved_);
    hideSaved_ = nullptr;
    hideCount_ = hideCapacity_ = hideRevision_ = 0;
}

bool Model::load(const char* path) {
    unload();
    FILE* f = fopen(path, "rb");
    if (!f) {
        TT_LOG("model: cannot open %s", path);
        return false;
    }
    // Street takeovers load many small models together. Their header,
    // tables and payload use absolute seeks. Avoid refilling a 32 KiB
    // buffer for each seek before the single contiguous payload read.
    if (strstr(path, "/data/cogbldg/") || strstr(path, "_cogsign.ttm"))
        setvbuf(f, nullptr, _IONBF, 0);
    else
        setvbuf(f, nullptr, _IOFBF, 32 * 1024);
    // A pooled (v2) model reads its textures from textures.ttp next to it.
    FILE* pool = nullptr;
    Header h;
    if (readAt(f, 0, &h, sizeof(h)) && !memcmp(h.magic, "TTM1", 4) && h.version == kPooledVersion) {
        char poolPath[160];
        const char* slash = strrchr(path, '/');
        const int dir = slash ? static_cast<int>(slash - path + 1) : 0;
        snprintf(poolPath, sizeof(poolPath), "%.*stextures.ttp", dir, path);
        pool = fopen(poolPath, "rb");
        char magic[8] = {};
        if (pool && (fread(magic, 1, 8, pool) != 8 || memcmp(magic, "TTP1\x01\0\0\0", 8))) {
            fclose(pool);
            pool = nullptr;
        }
        if (!pool) TT_LOG("model: %s needs %s (missing or bad)", path, poolPath);
    }
    const bool ok = loadFrom(f, 0, path, pool);
    if (pool) fclose(pool);
    fclose(f);
    return ok;
}

void Model::swap(Model& o) {
    std::swap(numTextures_, o.numTextures_);
    std::swap(numBatches_, o.numBatches_);
    std::swap(numVertices_, o.numVertices_);
    std::swap(numIndices_, o.numIndices_);
    for (int i = 0; i < 3; i++) {
        std::swap(posScale_[i], o.posScale_[i]);
        std::swap(posOffset_[i], o.posOffset_[i]);
        std::swap(boundsMin_[i], o.boundsMin_[i]);
        std::swap(boundsMax_[i], o.boundsMax_[i]);
    }
    std::swap(textures_, o.textures_);
    std::swap(batches_, o.batches_);
    std::swap(boundsAt_, o.boundsAt_);
    std::swap(vertices_, o.vertices_);
    std::swap(indices_, o.indices_);
    std::swap(linearBytes_, o.linearBytes_);
    std::swap(absoluteIndices_, o.absoluteIndices_);
    std::swap(signFonts_, o.signFonts_);
    std::swap(hideRevision_, o.hideRevision_);
    std::swap(hideSaved_, o.hideSaved_);
    std::swap(hideCount_, o.hideCount_);
    std::swap(hideCapacity_, o.hideCapacity_);
}

void Model::setHidden(u32 revision, HideTest hide, void* user, HideBatch prepare) {
    if (revision == hideRevision_ || !indices_) return;
    for (u32 k = 0; k < hideCount_; ++k) {
        const u32 at = hideSaved_[2 * k];
        indices_[at + 1] = static_cast<u16>(hideSaved_[2 * k + 1]);
        indices_[at + 2] = static_cast<u16>(hideSaved_[2 * k + 1] >> 16);
    }
    const bool restored = hideCount_ != 0;
    hideCount_ = 0;
    hideRevision_ = revision;
    if (hide) {
        const s16* v = static_cast<const s16*>(vertices_);
        const auto* bounds = boundsData();
        for (u16 b = 0; b < numBatches_; ++b) {
            const Batch& bt = batches_[b];
            if (bounds && prepare && !prepare(user, &bounds[b])) continue;
            const u32 base = absoluteIndices_ ? 0 : bt.firstVertex;
            const u32 end = bt.firstIndex + bt.numIndices;
            // Street atlases can combine thousands of faces in one box.
            // The original triangle order still groups nearby faces.
            constexpr u32 kRun = 3 * 48;
            const bool split = prepare && bt.numIndices > 3 * 320;
            for (u32 first = bt.firstIndex, limit; first < end; first = limit) {
                limit = split && end - first > kRun ? first + kRun : end;
                if (prepare && (split || !bounds)) {
                    BatchBounds local;
                    const bool valid = bt.firstVertex <= numVertices_ && bt.numVertices <= numVertices_ - bt.firstVertex &&
                        measureRange(local, v + bt.firstVertex * 8, indices_ + first, limit - first,
                                     absoluteIndices_ ? bt.firstVertex : 0, bt.numVertices, posScale_, posOffset_);
                    if (!prepare(user, valid ? &local : nullptr)) continue;
                }
                for (u32 i = first; i + 2 < limit; i += 3) {
                    float p[3][3];
                    bool ok = true;
                    for (int c = 0; c < 3; ++c) {
                        const u32 vi = base + indices_[i + c];
                        if (vi >= numVertices_) { ok = false; break; }
                        for (int k = 0; k < 3; ++k) p[c][k] = v[vi * 8 + k] * posScale_[k] + posOffset_[k];
                    }
                    if (!ok || !hide(user, p[0], p[1], p[2])) continue;
                    if (hideCount_ == hideCapacity_) {
                        const u32 cap = hideCapacity_ ? hideCapacity_ * 2 : 256;
                        u32* grown = static_cast<u32*>(realloc(hideSaved_, cap * 2 * sizeof(u32)));
                        if (!grown) { limit = end; break; }
                        hideSaved_ = grown;
                        hideCapacity_ = cap;
                    }
                    hideSaved_[2 * hideCount_] = i;
                    hideSaved_[2 * hideCount_ + 1] = u32(indices_[i + 1]) | u32(indices_[i + 2]) << 16;
                    ++hideCount_;
                    indices_[i + 1] = indices_[i + 2] = indices_[i];
                }
            }
        }
    }
    if (!hideCount_ && !restored) return;
#ifdef __3DS__
    GSPGPU_FlushDataCache(indices_, numIndices_ * sizeof(u16));
#endif
}

void Model::setSignLodBias(float bias) {
#ifdef __3DS__
    for (u16 i = 0; i < numTextures_ && i < 32; ++i)
        if (textures_[i].data && (signFonts_ >> i & 1u)) C3D_TexSetLodBias(&textures_[i], bias);
#else
    (void)bias;
#endif
}

void Model::applyAnisoLodBias() {
#ifdef __3DS__
    for (u16 b = 0; b < numBatches_; ++b) {
        const Batch& bt = batches_[b];
        if ((bt.flags & 2) && bt.texture < numTextures_ && textures_[bt.texture].data)
            C3D_TexSetLodBias(&textures_[bt.texture], kAnisoLodBias);
    }
#endif
}

bool Model::loadFrom(FILE* f, u32 base, const char* label, FILE* pool) {
    unload();
    const char* path = label ? label : "(embedded)";

    Header h;
    TexEntry* texEntries = nullptr;
    bool ok = readAt(f, base, &h, sizeof(h)) && memcmp(h.magic, "TTM1", 4) == 0 &&
              (h.version == kVersion || (h.version == kPooledVersion && pool)) && (h.flags & ~u16{1}) == 0 &&
              geometryFits(h);
    if (!ok) {
        TT_LOG("model: bad header in %s", path);
        return false;
    }

    numTextures_ = h.numTextures;
    numBatches_ = h.numBatches;
    numVertices_ = h.numVertices;
    numIndices_ = h.numIndices;
    memcpy(posScale_, h.posScale, sizeof(posScale_));
    memcpy(posOffset_, h.posOffset, sizeof(posOffset_));
    for (int i = 0; i < 3; i++) {
        boundsMin_[i] = posOffset_[i] - 32767.0f * posScale_[i];
        boundsMax_[i] = posOffset_[i] + 32767.0f * posScale_[i];
    }

    batches_ = static_cast<Batch*>(malloc(sizeof(Batch) * numBatches_));
    texEntries = static_cast<TexEntry*>(malloc(sizeof(TexEntry) * (numTextures_ ? numTextures_ : 1)));
    textures_ = static_cast<C3D_Tex*>(calloc(numTextures_ ? numTextures_ : 1, sizeof(C3D_Tex)));
    {
        mem::LinearGuard g;
        vertices_ = linearAlloc(numVertices_ * kVertexSize);
        indices_ = static_cast<u16*>(linearAlloc(numIndices_ * sizeof(u16)));
    }
    ok = batches_ && texEntries && textures_ && vertices_ && indices_;
    ok = ok && readAt(f, base + h.batchTableOffset, batches_, sizeof(Batch) * numBatches_);
    ok = ok && readAt(f, base + h.texTableOffset, texEntries, sizeof(TexEntry) * numTextures_);
    if (ok && !base && h.version == kVersion)
        restoreToonEyeSlots(path, batches_, numBatches_, texEntries, numTextures_);
    // Existing HQ bakes put the four cutout diagrams on layer zero, only
    // 0.025 units off their walls. Use the same depth bias as other decals.
    for (u16 i = 0; ok && i < numBatches_; ++i) {
        Batch& b = batches_[i];
        if (b.layer || b.blend != kBlendAlphaTest || b.texture >= numTextures_ || b.numIndices != 6) continue;
        const char* name = texEntries[b.texture].name;
        if (!strncmp(name, "whaleDiagram", 32) || !strncmp(name, "elephantDiagram", 32) ||
            !strncmp(name, "flowerDiagram", 32) || !strncmp(name, "gorillaDiagram", 32)) b.layer = 1;
    }
    FILE* texFile = h.version == kPooledVersion ? pool : f;
    for (u16 i = 0; ok && texFile == f && i < numTextures_; i++) texEntries[i].dataOffset += base; // file-relative
    // One read of the vertex, index and inline-texture span. Textures are already
    // Morton-tiled at bake time; this copies them into the C3D_Tex. Header flags
    // bit0 means indices were stored absolute, so the rebase is skipped.
    const u32 vertBytes = numVertices_ * kVertexSize;
    const u32 indexBytes = numIndices_ * sizeof(u16);
    u32 spanLo = base + h.vertexOffset;
    u32 spanHi = spanLo + vertBytes;
    const u32 indexAt = base + h.indexOffset;
    if (indexAt < spanLo) spanLo = indexAt;
    if (indexAt + indexBytes > spanHi) spanHi = indexAt + indexBytes;
    if (ok && h.version != kPooledVersion) {
        for (u16 i = 0; i < numTextures_; i++) {
            const u32 at = texEntries[i].dataOffset;
            if (at < spanLo) spanLo = at;
            if (at + texEntries[i].dataSize > spanHi) spanHi = at + texEntries[i].dataSize;
        }
    }
    uint8_t* blob = nullptr;
    const u32 spanBytes = spanHi > spanLo ? spanHi - spanLo : 0;
    constexpr u32 kOneReadCap = 6u * 1024u * 1024u;
    if (ok && spanBytes > 0 && spanBytes <= kOneReadCap) {
        blob = static_cast<uint8_t*>(malloc(spanBytes));
        // Scratch is optional. On a fragmented heap use the direct reads below.
        if (blob) {
            const u64 t0 = loadprof::nowUs();
            ok = readAt(f, spanLo, blob, spanBytes);
            loadprof::addRead(spanBytes, static_cast<u32>(loadprof::nowUs() - t0));
        }
    }
    auto fromBlob = [&](u32 fileOff, u32 bytes) -> const uint8_t* {
        if (!blob || fileOff < spanLo || fileOff > spanHi || bytes > spanHi - fileOff) return nullptr;
        return blob + (fileOff - spanLo);
    };
    {
        const u64 t0 = loadprof::nowUs();
        if (const uint8_t* src = ok ? fromBlob(base + h.vertexOffset, vertBytes) : nullptr)
            memcpy(vertices_, src, vertBytes);
        else if (ok) {
            ok = readAt(f, base + h.vertexOffset, vertices_, vertBytes);
            loadprof::addRead(vertBytes, 0);
        }
        if (const uint8_t* src = ok ? fromBlob(base + h.indexOffset, indexBytes) : nullptr)
            memcpy(indices_, src, indexBytes);
        else if (ok) {
            ok = readAt(f, base + h.indexOffset, indices_, indexBytes);
            loadprof::addRead(indexBytes, 0);
        }
        const bool absolute = ok && (h.flags & 1);
        if (ok && numVertices_ <= 0x10000) {
            for (u16 b = 0; ok && b < numBatches_; b++) {
                const Batch& bt = batches_[b];
                ok = bt.firstVertex <= numVertices_ && bt.numVertices <= numVertices_ - bt.firstVertex &&
                     bt.firstIndex <= numIndices_ && bt.numIndices <= numIndices_ - bt.firstIndex;
                if (!ok) break;
                u16* idx = indices_ + bt.firstIndex;
                const u32 baseV = bt.firstVertex;
                for (u32 i = 0; i < bt.numIndices; i++) {
                    if (absolute) {
                        if (idx[i] < baseV || idx[i] >= baseV + bt.numVertices) ok = false;
                    } else {
                        if (idx[i] >= bt.numVertices) ok = false;
                        idx[i] = static_cast<u16>(idx[i] + baseV);
                    }
                }
            }
            absoluteIndices_ = ok;
        }
        loadprof::addParse(static_cast<u32>(loadprof::nowUs() - t0));
    }
    if (ok) {
        linearBytes_ = vertBytes + indexBytes;
        GSPGPU_FlushDataCache(vertices_, vertBytes);
        GSPGPU_FlushDataCache(indices_, indexBytes);
    }

    for (u16 i = 0; ok && i < numTextures_; i++) {
        const u64 t0 = loadprof::nowUs();
        // Pooled (v2) offsets point into textures.ttp, not this file's span.
        const uint8_t* src = texFile == f ? fromBlob(texEntries[i].dataOffset, texEntries[i].dataSize) : nullptr;
        if (src) {
            // loadTexture reads from the file; copy into a tiny memfile only when the
            // span missed. The span hit is a memcpy into the linear texture below.
            C3D_TexInitParams p{};
            p.width = texEntries[i].width;
            p.height = texEntries[i].height;
            p.maxLevel = texEntries[i].mipLevels ? texEntries[i].mipLevels - 1 : 0;
            p.format = static_cast<GPU_TEXCOLOR>(texEntries[i].format);
            p.type = GPU_TEX_2D;
            p.onVram = false;
            bool inited;
            {
                mem::LinearGuard g;
                inited = C3D_TexInitWithParams(&textures_[i], nullptr, p);
            }
            const u32 total = inited ? C3D_TexCalcTotalSize(textures_[i].size, textures_[i].maxLevel) : 0;
            if (!inited || total != texEntries[i].dataSize) {
                if (inited) {
                    mem::LinearGuard g;
                    C3D_TexDelete(&textures_[i]);
                }
                textures_[i] = C3D_Tex{};
                ok = false;
            } else {
                memcpy(textures_[i].data, src, total);
                C3D_TexFlush(&textures_[i]);
                C3D_TexSetFilter(&textures_[i], GPU_LINEAR, GPU_LINEAR);
                if (textures_[i].maxLevel > 0) C3D_TexSetFilterMipmap(&textures_[i], GPU_LINEAR);
                C3D_TexSetWrap(&textures_[i], static_cast<GPU_TEXTURE_WRAP_PARAM>(texEntries[i].wrapS),
                               static_cast<GPU_TEXTURE_WRAP_PARAM>(texEntries[i].wrapT));
            }
        } else {
            const u64 tr = loadprof::nowUs();
            ok = loadTexture(texFile, texEntries[i], &textures_[i]);
            loadprof::addRead(texEntries[i].dataSize, static_cast<u32>(loadprof::nowUs() - tr));
        }
        loadprof::addTexUpload(static_cast<u32>(loadprof::nowUs() - t0));
        if (ok) linearBytes_ += texEntries[i].dataSize;
        if (ok && i < 32 && signFontTexture(texEntries[i])) signFonts_ |= 1u << i;
    }
    free(blob);

    free(texEntries);
    if (!ok) {
        TT_LOG("model: failed to load %s", path);
        unload();
        return false;
    }
    applyAnisoLodBias();
    TT_LOG("model: %s: %lu tris, %u batches, %u tex, %lu KB linear", path, (unsigned long)numTriangles(),
           numBatches_, numTextures_, (unsigned long)(linearBytes_ / 1024));
    return true;
}

namespace {

u32 elapsedUs(u64 t0) {
    return static_cast<u32>((svcGetSystemTick() - t0) / (SYSCLOCK_ARM11 / 1000000));
}

} // namespace

void ModelStaging::reset() {
    free(batches_);
    free(tex_);
    free(verts_);
    free(indices_);
    free(texBytes_);
    free(texOff_);
    batches_ = nullptr;
    tex_ = nullptr;
    verts_ = nullptr;
    indices_ = nullptr;
    texBytes_ = nullptr;
    texOff_ = nullptr;
    stage_ = Stage::Empty;
    version_ = numTextures_ = numBatches_ = 0;
    numVertices_ = numIndices_ = 0;
    vertBytes_ = indexBytes_ = copiedV_ = copiedI_ = flushedV_ = flushedI_ = 0;
    rebased_ = texDone_ = 0;
    rebasedAt_ = 0;
    texFilled_ = 0;
    texReady_ = false;
    rebaseOk_ = true;
    absolute_ = false;
    hasBounds_ = false;
}

ModelStaging::~ModelStaging() { reset(); }

bool ModelStaging::read(FILE* f, u32 base, u32 chunkBytes, FILE* pool, bool computeBounds) {
    reset();
    Header h;
    if (!readAt(f, base, &h, sizeof(h)) || memcmp(h.magic, "TTM1", 4) ||
        (h.version != kVersion && h.version != kPooledVersion) ||
        (h.version == kPooledVersion && !pool) || (h.flags & ~u16{1}) != 0 || !geometryFits(h)) {
        return false;
    }
    version_ = h.version;
    numTextures_ = h.numTextures;
    numBatches_ = h.numBatches;
    numVertices_ = h.numVertices;
    numIndices_ = h.numIndices;
    absolute_ = (h.flags & 1) != 0;
    memcpy(posScale_, h.posScale, sizeof(posScale_));
    memcpy(posOffset_, h.posOffset, sizeof(posOffset_));
    vertBytes_ = numVertices_ * kVertexSize;
    indexBytes_ = numIndices_ * sizeof(u16);
    // Extend the existing table rather than adding another worker allocation.
    // If the extra storage cannot fit, fall back to drawing all batches.
    const size_t tableBytes = sizeof(Batch) * (numBatches_ ? numBatches_ : 1);
    if (computeBounds && numBatches_)
        batches_ = static_cast<Batch*>(malloc(tableBytes + sizeof(BatchBounds) * numBatches_));
    const bool reserved = batches_ != nullptr;
    if (!reserved) batches_ = static_cast<Batch*>(malloc(tableBytes));
    tex_ = static_cast<TexEntry*>(malloc(sizeof(TexEntry) * (numTextures_ ? numTextures_ : 1)));
    verts_ = static_cast<u8*>(malloc(vertBytes_ ? vertBytes_ : 1));
    indices_ = static_cast<u16*>(malloc(indexBytes_ ? indexBytes_ : 1));
    texOff_ = static_cast<u32*>(calloc(numTextures_ ? numTextures_ : 1, sizeof(u32)));
    if (!batches_ || !tex_ || !verts_ || !indices_ || !texOff_ ||
        !readAt(f, base + h.batchTableOffset, batches_, sizeof(Batch) * numBatches_) ||
        !readAt(f, base + h.texTableOffset, tex_, sizeof(TexEntry) * numTextures_)) {
        reset();
        return false;
    }
    FILE* texFile = h.version == kPooledVersion ? pool : f;
    u32 bytes = 0;
    for (u16 i = 0; i < numTextures_; i++) {
        if (texFile == f) tex_[i].dataOffset += base;
        if (tex_[i].dataSize > mem::kLinearBudget - bytes) {
            reset();
            return false;
        }
        texOff_[i] = bytes;
        bytes += tex_[i].dataSize;
    }
    texBytes_ = static_cast<u8*>(malloc(bytes ? bytes : 1));
    if (!texBytes_) {
        reset();
        return false;
    }
    // One read of the vertex, index and inline-texture span. GPU upload stays in pump().
    // TZ3 also pools textures, but in this same file after all the meshes.
    // Spanning the gap to a pool page read up to 6 MiB for one small far mesh.
    u32 spanLo = base + h.vertexOffset;
    u32 spanHi = spanLo + vertBytes_;
    const u32 indexAt = base + h.indexOffset;
    if (indexAt < spanLo) spanLo = indexAt;
    if (indexAt + indexBytes_ > spanHi) spanHi = indexAt + indexBytes_;
    if (texFile == f) {
        for (u16 i = 0; i < numTextures_; i++) {
            const u32 at = tex_[i].dataOffset;
            if (at < base || at - base >= chunkBytes) continue;
            if (at < spanLo) spanLo = at;
            if (at + tex_[i].dataSize > spanHi) spanHi = at + tex_[i].dataSize;
        }
    }
    constexpr u32 kOneReadCap = 6u * 1024u * 1024u;
    const u32 spanBytes = spanHi > spanLo ? spanHi - spanLo : 0;
    uint8_t* blob = nullptr;
    bool spanned = false;
    if (spanBytes > 0 && spanBytes <= kOneReadCap) {
        blob = static_cast<uint8_t*>(malloc(spanBytes));
        if (blob) {
            const u64 t0 = loadprof::nowUs();
            spanned = readAt(f, spanLo, blob, spanBytes);
            loadprof::addRead(spanBytes, static_cast<u32>(loadprof::nowUs() - t0));
        }
    }
    auto fromBlob = [&](u32 fileOff, u32 n) -> const uint8_t* {
        if (!spanned || fileOff < spanLo || fileOff > spanHi || n > spanHi - fileOff) return nullptr;
        return blob + (fileOff - spanLo);
    };
    bool ok = true;
    if (const uint8_t* src = fromBlob(base + h.vertexOffset, vertBytes_)) memcpy(verts_, src, vertBytes_);
    else ok = readAt(f, base + h.vertexOffset, verts_, vertBytes_);
    if (ok) {
        if (const uint8_t* src = fromBlob(base + h.indexOffset, indexBytes_)) memcpy(indices_, src, indexBytes_);
        else ok = readAt(f, base + h.indexOffset, indices_, indexBytes_);
    }
    for (u16 i = 0; ok && i < numTextures_;) {
        const u32 at = tex_[i].dataOffset;
        u32 size = tex_[i].dataSize;
        auto* dst = texBytes_ + texOff_[i++];
        if (const uint8_t* src = texFile == f ? fromBlob(at, size) : nullptr) {
            memcpy(dst, src, size);
            continue;
        }
        // Consecutive pages are already in staging order. A shared page
        // elsewhere in the pool starts a fresh read, without extra scratch.
        while (i < numTextures_ && tex_[i].dataOffset == at + size)
            size += tex_[i++].dataSize;
        const u64 t0 = loadprof::nowUs();
        ok = readAt(texFile, at, dst, size);
        loadprof::addRead(size, static_cast<u32>(loadprof::nowUs() - t0));
    }
    free(blob);
    if (!ok) {
        reset();
        return false;
    }
    hasBounds_ = reserved && measureBatches(h, batches_, verts_, indices_);
    stage_ = Stage::Copy;
    return true;
}

void ModelStaging::restoreLegacyGround(u32 branch) {
    for (u16 i = 0; i < numBatches_; ++i) {
        Batch& b = batches_[i];
        if (b.texture >= numTextures_ || b.blend != kBlendOpaque || b.flags || b.tint || b.layer || b.texSlot) continue;
        const TexEntry& e = tex_[b.texture];
        if (e.format == GPU_ETC1 && e.wrapS == GPU_REPEAT && e.wrapT == GPU_REPEAT &&
            legacyGround(branch, e.width, e.height, e.mipLevels, e.name))
            b.flags |= 2; // pump applies the same bias as current bakes
    }
}

ModelStaging::Result ModelStaging::pump(Model& dst, u32 budgetUs) {
    if (stage_ == Stage::Done) return Result::Complete;
    if (stage_ == Stage::Empty) return Result::Error;
    const u64 t0 = svcGetSystemTick();
    auto over = [&]() { return elapsedUs(t0) >= budgetUs; };
    constexpr u32 kSlice = 64 * 1024;

    if (stage_ == Stage::Copy && !dst.vertices_) {
        dst.unload();
        dst.numTextures_ = numTextures_;
        dst.numVertices_ = numVertices_;
        dst.numIndices_ = numIndices_;
        memcpy(dst.posScale_, posScale_, sizeof(posScale_));
        memcpy(dst.posOffset_, posOffset_, sizeof(posOffset_));
        for (int i = 0; i < 3; i++) {
            dst.boundsMin_[i] = posOffset_[i] - 32767.0f * posScale_[i];
            dst.boundsMax_[i] = posOffset_[i] + 32767.0f * posScale_[i];
        }
        dst.textures_ = static_cast<C3D_Tex*>(calloc(numTextures_ ? numTextures_ : 1, sizeof(C3D_Tex)));
        {
            mem::LinearGuard g;
            dst.vertices_ = linearAlloc(vertBytes_ ? vertBytes_ : 1);
            dst.indices_ = static_cast<u16*>(linearAlloc(indexBytes_ ? indexBytes_ : 1));
        }
        if (!dst.textures_ || !dst.vertices_ || !dst.indices_) {
            dst.unload();
            reset();
            return Result::Error;
        }
        // The buffers are the whole mesh. Copying vertices in this same call is
        // the post-card hitch: Azahar's tick does not move during memcpy, so a
        // time check never stops the loop. The next pump copies 64 KB.
        return Result::Pending;
    }
    // Bytes copied or rewritten this call. A stuck tick still ends the pump
    // after one 64 KB slice; a running tick stops only at budgetUs.
    u32 worked = 0;
    auto sliceDone = [&](u32 bytes) {
        worked += bytes;
        if (over()) return true;
        return elapsedUs(t0) == 0 && worked >= kSlice;
    };
    if (stage_ == Stage::Copy) {
        auto* dstV = static_cast<u8*>(dst.vertices_);
        while (copiedV_ < vertBytes_) {
            const u32 n = copiedV_ + kSlice < vertBytes_ ? kSlice : vertBytes_ - copiedV_;
            memcpy(dstV + copiedV_, verts_ + copiedV_, n);
            copiedV_ += n;
            if (sliceDone(n)) return Result::Pending;
        }
        auto* dstI = reinterpret_cast<u8*>(dst.indices_);
        while (copiedI_ < indexBytes_) {
            const u32 n = copiedI_ + kSlice < indexBytes_ ? kSlice : indexBytes_ - copiedI_;
            memcpy(dstI + copiedI_, reinterpret_cast<u8*>(indices_) + copiedI_, n);
            copiedI_ += n;
            if (sliceDone(n)) return Result::Pending;
        }
        stage_ = Stage::Rebase;
    }
    if (stage_ == Stage::Rebase) {
        if (numVertices_ <= 0x10000) {
            while (rebased_ < numBatches_) {
                const Batch& bt = batches_[rebased_];
                if (rebasedAt_ == 0) {
                    rebaseOk_ = rebaseOk_ && bt.firstVertex <= numVertices_ &&
                                bt.numVertices <= numVertices_ - bt.firstVertex &&
                                bt.firstIndex <= numIndices_ && bt.numIndices <= numIndices_ - bt.firstIndex;
                }
                if (rebaseOk_) {
                    u16* idx = dst.indices_ + bt.firstIndex;
                    constexpr u32 kIndexSlice = kSlice / sizeof(u16);
                    while (rebasedAt_ < bt.numIndices) {
                        const u32 left = bt.numIndices - rebasedAt_;
                        const u32 n = left > kIndexSlice ? kIndexSlice : left;
                        for (u32 i = 0; i < n; i++) {
                            const u32 at = rebasedAt_ + i;
                            if (absolute_) {
                                if (idx[at] < bt.firstVertex || idx[at] >= bt.firstVertex + bt.numVertices)
                                    rebaseOk_ = false;
                            } else {
                                if (idx[at] >= bt.numVertices) rebaseOk_ = false;
                                else idx[at] = static_cast<u16>(idx[at] + bt.firstVertex);
                            }
                        }
                        rebasedAt_ += n;
                        if (sliceDone(n * sizeof(u16))) return Result::Pending;
                    }
                }
                rebased_++;
                rebasedAt_ = 0;
                if (over()) return Result::Pending;
            }
            dst.absoluteIndices_ = rebaseOk_;
        }
        if (!rebaseOk_) {
            dst.unload();
            reset();
            return Result::Error;
        }
        stage_ = Stage::Flush;
    }
    if (stage_ == Stage::Flush) {
        while (flushedV_ < vertBytes_) {
            const u32 n = flushedV_ + kSlice < vertBytes_ ? kSlice : vertBytes_ - flushedV_;
            GSPGPU_FlushDataCache(static_cast<u8*>(dst.vertices_) + flushedV_, n);
            flushedV_ += n;
            if (sliceDone(n)) return Result::Pending;
        }
        while (flushedI_ < indexBytes_) {
            const u32 n = flushedI_ + kSlice < indexBytes_ ? kSlice : indexBytes_ - flushedI_;
            GSPGPU_FlushDataCache(reinterpret_cast<u8*>(dst.indices_) + flushedI_, n);
            flushedI_ += n;
            if (sliceDone(n)) return Result::Pending;
        }
        dst.linearBytes_ = vertBytes_ + indexBytes_;
        stage_ = Stage::Textures;
    }
    if (stage_ == Stage::Textures) {
        // One texture used to be copied and flushed whole. A 15-texture near
        // mesh is ~566 KB and that single pump was a 133 ms hitch. Copy and
        // flush 64 KB at a time; the model is not drawn until Complete.
        while (texDone_ < numTextures_) {
            if (over() && !texReady_) return Result::Pending;
            C3D_Tex* tex = &dst.textures_[texDone_];
            const TexEntry& e = tex_[texDone_];
            if (!texReady_) {
                C3D_TexInitParams p{};
                p.width = e.width;
                p.height = e.height;
                p.maxLevel = e.mipLevels ? e.mipLevels - 1 : 0;
                p.format = static_cast<GPU_TEXCOLOR>(e.format);
                p.type = GPU_TEX_2D;
                p.onVram = false;
                bool inited;
                {
                    mem::LinearGuard g;
                    inited = C3D_TexInitWithParams(tex, nullptr, p);
                }
                if (!inited) {
                    *tex = C3D_Tex{};
                    dst.unload();
                    reset();
                    return Result::Error;
                }
                const u32 total = C3D_TexCalcTotalSize(tex->size, tex->maxLevel);
                if (total != e.dataSize || !texBytes_) {
                    // unload owns the current texture and acquires LinearGuard.
                    dst.unload();
                    reset();
                    return Result::Error;
                }
                texReady_ = true;
                texFilled_ = 0;
                if (over() || elapsedUs(t0) == 0) return Result::Pending;
            }
            const u8* src = texBytes_ + texOff_[texDone_];
            while (texFilled_ < e.dataSize) {
                const u32 n = texFilled_ + kSlice < e.dataSize ? kSlice : e.dataSize - texFilled_;
                memcpy(static_cast<u8*>(tex->data) + texFilled_, src + texFilled_, n);
                GSPGPU_FlushDataCache(static_cast<u8*>(tex->data) + texFilled_, n);
                texFilled_ += n;
                if (sliceDone(n)) return Result::Pending;
            }
            C3D_TexSetFilter(tex, GPU_LINEAR, GPU_LINEAR);
            if (tex->maxLevel > 0) C3D_TexSetFilterMipmap(tex, GPU_LINEAR);
            C3D_TexSetWrap(tex, static_cast<GPU_TEXTURE_WRAP_PARAM>(e.wrapS),
                           static_cast<GPU_TEXTURE_WRAP_PARAM>(e.wrapT));
            dst.linearBytes_ += e.dataSize;
            if (texDone_ < 32 && signFontTexture(e)) dst.signFonts_ |= 1u << texDone_;
            texDone_++;
            texReady_ = false;
            texFilled_ = 0;
            if (over()) return Result::Pending;
        }
        TT_LOG("model: staged %lu tris, %u batches, %u tex, %lu KB linear",
               (unsigned long)(numIndices_ / 3), numBatches_, numTextures_,
               (unsigned long)(dst.linearBytes_ / 1024));
        dst.batches_ = std::exchange(batches_, nullptr);
        dst.numBatches_ = numBatches_;
        dst.boundsAt_ = hasBounds_ ? numBatches_ : 0;
        dst.applyAnisoLodBias();
        reset(); // heap copy is in the model now
        stage_ = Stage::Done;
        return Result::Complete;
    }
    return Result::Error;
}

} // namespace tt::render
