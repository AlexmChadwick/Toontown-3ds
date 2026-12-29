// Run with tools/perf_test/hidden_replay.sh <data>/zones/*.tsb
#include <citro3d.h>
#include <citro2d.h>
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

// Unused drawing functions in cog_buildings.cpp are stripped at link time.
struct C3D_FogLut {};
struct C3D_RenderTarget {};
struct shaderProgram_s {};
struct DVLB_s {};
u64 osGetTime();
void Mtx_Identity(C3D_Mtx*);
void Mtx_Translate(C3D_Mtx*, float, float, float, bool);
void Mtx_RotateZ(C3D_Mtx*, float, bool);
void C2D_TextBufDelete(C2D_TextBuf);
C2D_TextBuf C2D_TextBufNew(unsigned);
void C2D_TextGetDimensions(const C2D_Text*, float, float, float*, float*);
constexpr int C2D_WithColor = 1;
u32 C2D_Color32f(float, float, float, float);
void C2D_DrawText(const C2D_Text*, int, float, float, float, float, float, u32);

#define private public
#include "render/model.h"
#include "world/cog_buildings.h"
#include "core/read_snapshot.h"
#undef private
#include "model_host.h"
#include "world/asset_loader.h"
#include "world/cog_buildings.cpp"

void tt::world::AssetLoader::cancel(tt::world::LoadTicket) {
    assert(false && "geometry replay has no queued asset tickets");
}

using tt::render::Model;
using tt::render::ModelStaging;
using tt::world::CogBuildings;

// Reference the complete three-corner or centroid test without broad phase.
// A keep box excludes a triangle from this block only.
static bool referenceMask(void* user, const float* a, const float* b, const float* c) {
    const auto& cog = *static_cast<const CogBuildings*>(user);
    const float centre[3] = {(a[0]+b[0]+c[0])/3, (a[1]+b[1]+c[1])/3, (a[2]+b[2]+c[2])/3};
    const float* pts[3] = {cog.hideFar_ ? centre : a, b, c};
    const int count = cog.hideFar_ ? 1 : 3;
    for (int h = 0; h < cog.numHidden_; ++h) {
        const auto& block = *cog.hidden_[h];
        bool near = true;
        for (int i = 0; i < count && near; ++i)
            for (int k = 0; k < 3; ++k)
                near = near && pts[i][k] >= block.lo[k] - .1f && pts[i][k] <= block.hi[k] + .1f;
        if (!near) continue;
        bool hide = false;
        for (int i = 0; i < block.numHide + block.numKeep; ++i) {
            if (i >= block.numHide && !hide) break;
            if (i < block.numHide && hide) continue;
            const auto& box = cog.boxes_[block.firstBox + i];
            bool all = true;
            float top = -1e30f;
            for (int p = 0; p < count && all; ++p) {
                float z = 0;
                all = tt::world::inBox(box.rows, box.lo, box.hi, pts[p], &z);
                top = std::max(top, z);
            }
            if (!all) continue;
            if (i >= block.numHide) {
                hide = false;
                break;
            }
            hide = top > .4f;
        }
        if (hide) return true;
    }
    return false;
}

static unsigned cases, nearModels, farModels;
static unsigned long long triangles, collapsed;
static unsigned revision = 0;
static void check(CogBuildings& cog, Model& model, bool far) {
    for (int k = 0; k < 3; ++k) {
        cog.hideLo_[k] = 1e30f;
        cog.hideHi_[k] = -1e30f;
        for (int h = 0; h < cog.numHidden_; ++h) {
            cog.hideLo_[k] = std::min(cog.hideLo_[k], cog.hidden_[h]->lo[k]);
            cog.hideHi_[k] = std::max(cog.hideHi_[k], cog.hidden_[h]->hi[k]);
        }
    }
    bool overlap = true;
    for (int k = 0; k < 3; ++k)
        overlap = overlap && model.boundsMin()[k] <= cog.hideHi_[k]+.1f && cog.hideLo_[k]-.1f <= model.boundsMax()[k];
    cog.hideFar_ = far;
    model.setHidden(++revision, overlap ? referenceMask : nullptr, &cog);
    const auto hidden = model.hideCount_;
    std::vector<u16> reference(model.indices(), model.indices() + model.numIndices_);
    const auto boundsAt = model.boundsAt_;
    for (bool staged : {true, false}) {
        model.boundsAt_ = staged ? boundsAt : 0;
        cog.hideRevision_ = ++revision;
        CogBuildings::zoneDrawHook(&cog, model, far);
        assert(model.hiddenRevision() == revision && model.hideCount_ == hidden);
        assert(!memcmp(model.indices(), reference.data(), reference.size()*sizeof(u16)));
        CogBuildings::zoneDrawHook(&cog, model, far);
        assert(model.hideCount_ == hidden);
    }
    model.boundsAt_ = boundsAt;
    ++cases;
    triangles += model.numTriangles();
    collapsed += hidden;
}

struct Chunk {
    u32 zone, vis[2], offset, size, pad[15], farOffset, farSize, rest[4];
};
static_assert(sizeof(Chunk) == 104);

static void street(std::string path) {
    const auto base = path.substr(0, path.size() - 4);
    const auto zone = std::stoi(base.substr(base.find_last_of('/') + 1));
    tt::data::SnapshotBytes input;
    assert(input.read(path.c_str()));
    snprintf(input.path_, sizeof(input.path_), "sdmc:/3ds/toontown3ds/data/zones/%d.tsb", zone);
    CogBuildings cog;
    cog.exteriorOk_ = true;
    cog.loadExterior(zone, &input);
    assert(cog.numBlocks_);
    FILE* f = fopen((base + ".tz").c_str(), "rb");
    u32 header[16];
    assert(f && fread(header, sizeof(header), 1, f) == 1 && !memcmp(header, "TZ01", 4));
    const unsigned version = header[1] & 0xffff;
    assert(!fseek(f, header[7], SEEK_SET));
    std::vector<Chunk> chunks(header[3]);
    for (auto& chunk : chunks) assert(fread(&chunk, version >= 2 ? 104 : 80, 1, f) == 1);
    for (const Chunk& q : chunks) {
        for (bool far : {false, true}) {
            const u32 off = far ? q.farOffset : q.offset;
            const u32 size = far ? q.farSize : q.size;
            if (!off || !size) continue;
            ModelStaging job;
            assert(job.read(f, off, size, nullptr, true));
            if (version < 3 && !far) job.restoreLegacyGround(zone);
            job.numTextures_ = 0; // GPU upload is not needed for this replay.
            Model model;
            while (job.pump(model, 10000) == ModelStaging::Result::Pending) {}
            assert(model.loaded());
            if (!model.numIndices_) continue;
            assert(model.batchBounds());
            far ? ++farModels : ++nearModels;
            std::vector<u16> pristine(model.indices(), model.indices() + model.numIndices_);
            // Stock stashes each owned block independently. Both orders of
            // the packed street must match the union of the individual masks.
            std::vector<u16> packed = pristine;
            for (int i = 0; i < cog.numBlocks_; ++i) {
                cog.numHidden_ = 1;
                cog.hidden_[0] = &cog.blocks_[i];
                check(cog, model, far);
                for (unsigned j = 0; j < model.numIndices_; ++j)
                    if (model.indices()[j] != pristine[j]) packed[j] = model.indices()[j];
            }
            cog.numHidden_ = std::min(cog.numBlocks_, CogBuildings::kMaxHidden);
            for (int i = 0; i < cog.numHidden_; ++i) cog.hidden_[i] = &cog.blocks_[i];
            check(cog, model, far);
            assert(!memcmp(packed.data(), model.indices(), packed.size() * sizeof(u16)));
            std::reverse(cog.hidden_, cog.hidden_ + cog.numHidden_);
            check(cog, model, far);
            assert(!memcmp(packed.data(), model.indices(), packed.size() * sizeof(u16)));
            if (zone == 2300) {
                cog.hidden_[0] = cog.findBlock(3);
                cog.hidden_[1] = cog.findBlock(37);
                cog.numHidden_ = 2;
                check(cog, model, far);
                if (q.zone == 2304 || q.zone == 2305 || q.zone == 2311) {
                    constexpr int runs = 100;
                    const auto start = std::clock();
                    for (int j = 0; j < runs; ++j) {
                        cog.hideRevision_ = ++revision;
                        CogBuildings::zoneDrawHook(&cog, model, far);
                    }
                    const double us = (std::clock()-start) * 1e6 / CLOCKS_PER_SEC / runs;
                    printf("%u %s %u/%u hidden, %.1f us/revision\n", q.zone, far ? "far" : "near",
                           model.hideCount_, model.numTriangles(), us);
                }
            }
            cog.numHidden_ = cog.hideRevision_ = 0;
            CogBuildings::zoneDrawHook(&cog, model, far);
            assert(!model.hideCount_ && !memcmp(model.indices(), pristine.data(), pristine.size()*sizeof(u16)));
        }
    }
    fclose(f);
    cog.unloadExterior();
}

int main(int argc, char** argv) {
    assert(argc > 1);
    for (int i = 1; i < argc; ++i) street(argv[i]);
    printf("%d street files, %u near + %u far models, %u cases, %llu triangles, %llu collapsed\n",
           argc - 1, nearModels, farModels, cases, triangles, collapsed);
}
