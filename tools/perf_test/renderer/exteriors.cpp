// Replay the actual TSB placements and TTM batches with recording GPU calls.
#define RECORD_EXTERIORS
#include "../exterior_fixture.h"
#include "render/near_clip.h"

using namespace tt::render;
void Mtx_Translate(C3D_Mtx*, float, float, float, bool) {}
static unsigned indexed, expanded, visible;
static void record(u32 count, const u16* indices) {
    assert(count && count % 3 == 0);
    const auto* src = static_cast<const u8*>(activeBuffers.data[0]);
    for (u32 i = 0; i < count; i += 3) {
        ClipVertex tri[3];
        for (int j = 0; j < 3; ++j)
            memcpy(tri+j, src + 16*(indices ? indices[i+j] : i+j), 16);
        assert(hasArea(tri[0], tri[1], tri[2]));
        for (const auto& v : tri) {
            const auto p = Mtx_MultiplyFVec4(&uploadedMatrix, FVec3_New(v.pos[0], v.pos[1], v.pos[2]));
            if (fabsf(p.x) <= p.w && fabsf(p.y) <= p.w && -p.w <= p.z && p.z <= 0) ++visible;
        }
    }
    (indices ? indexed : expanded) += count;
}
void C3D_DrawElements(int, u32 count, int, const u16* indices) { record(count, indices); }
void C3D_DrawArrays(int, int first, u32 count) {
    assert(!first);
    record(count, nullptr);
}

static void camera(float x, float y, float dx, float dy) {
    const float f = 520, scale = 1.f/tanf(kTopFovYDeg * 0.00872664626f);
    testProjection.r[0] = FVec4_New(0, scale, 0, 0);
    testProjection.r[1] = FVec4_New(-scale*.6f, 0, 0, 0);
    testProjection.r[2] = FVec4_New(0, 0, 1/(1-f), f/(1-f));
    testProjection.r[3] = FVec4_New(0, 0, -1, 0);
    Mtx_Identity(&testView);
    testView.r[0] = FVec4_New(dy, -dx, 0, dx*y-dy*x);
    testView.r[1] = FVec4_New(0, 0, 1, -5);
    testView.r[2] = FVec4_New(-dx, -dy, 0, dx*x+dy*y);
}

int main(int argc, char** argv) {
    assert(argc == 2);
    const std::string dir = std::string(argv[1]) + "/";
    tt::data::SnapshotBytes input;
    assert(input.read((dir+"zones/3200.tsb").c_str()));
    strcpy(input.path_, "sdmc:/3ds/toontown3ds/data/zones/3200.tsb");
    CogBuildings cog;
    cog.exteriorOk_ = true;
    cog.loadExterior(3200, &input);
    geometry(cog.cogdoShell_, dir+"cogdo/shell.ttm");
    geometry(cog.suitDoor_, dir+"cogbldg/suit_door.ttm");
    geometry(cog.signs_, dir+"zones/3200_cogsign.ttm");
    for (int i = 0; i < 10; ++i)
        geometry(cog.cogdoWalls_[i], dir+"cogbldg/cogdo_wall_"+std::to_string(i)+".ttm");
    for (int id : {3, 15, 19}) {
        const int i = cog.numHidden_++;
        cog.hidden_[i] = cog.findBlock(id);
        assert(cog.hidden_[i]);
        cog.hiddenDept_[i] = CogBuildings::kFieldOffice;
        cog.measureExterior(i, cog.hiddenDept_[i], *cog.hidden_[i]);
    }
    static tt::net::Client client;
    Renderer r;
    assert(r.init());
    setActiveQuality(false, true);
    camera(215, 288, sqrtf(.5f), -sqrtf(.5f));
    u32 reserved = 0;
    for (int sign : {-1, 1}) {
        r.beginWorld(r.topLeft(), FVec3_New(215,288,5), {}, 1, sign);
        if (sign < 0) {
            r.beginExteriorPlan();
            cog.drawReplacements(r, client, 0);
            assert(r.endExteriorPlan() && !indexed && !expanded);
            reserved = r.scratchUsed_;
            // All crossings at this pose are outside the stereo pair.
            assert(!reserved && r.numRuns_);
            // Even if effects claim the remainder, neither eye needs more.
            r.scratchUsed_ = 65536;
        }
        indexed = expanded = 0;
        cog.drawReplacements(r, client, 0);
        assert(!r.stats().modelsSkipped && indexed);
        printf("3200 blocks 3,15,19 eye %d: %u indexed, %u expanded vertices, %u shared bytes\n",
               sign, indexed, expanded, reserved);
        for (int batch : {1, 2}) {
            r.setOnlyBatch(batch);
            visible = indexed = expanded = 0;
            r.drawExterior(cog.cogdoShell_, tt::world::toMtx(cog.hidden_[2]->landmark));
            assert(indexed && !expanded && !r.stats().modelsSkipped);
            assert(visible == (batch == 1 ? (sign < 0 ? 24u : 21u) : (sign < 0 ? 297u : 277u)));
        }
        r.setOnlyBatch(-1);
        r.endWorld();
    }
    Model wall;
    geometry(wall, dir+"cogbldg/suit_wall_0.ttm");
    camera(11.03120f, .3f, -1, 0);
    C3D_Mtx world;
    Mtx_Identity(&world);
    world.r[0].x = world.r[2].z = 10;
    // One byte short must fail before any submission. With exactly
    // enough room both eyes share the two surviving fan triangles.
    r.beginWorld(r.topLeft(), FVec3_New(11.03120f,.3f,5), {}, 1, -1);
    r.scratchUsed_ = 65536 - 95;
    r.beginExteriorPlan();
    indexed = expanded = 0;
    r.drawExterior(wall, world);
    assert(!r.endExteriorPlan() && !indexed && !expanded);
    r.endWorld();
    // A second placement fails after the first has already reserved a run.
    // Roll back only this plan, leaving earlier frame allocations intact.
    r.beginWorld(r.topLeft(), FVec3_New(11.03120f,.3f,5), {}, 1, -1);
    r.scratchUsed_ = 65536 - 96;
    r.scratch_[r.scratchUsed_ - 1] = 0x5a;
    r.beginExteriorPlan();
    r.drawExterior(wall, world);
    assert(r.scratchUsed_ == 65536 && r.numRuns_ && r.numClipped_);
    auto shifted = world;
    shifted.r[1].w = .01f;
    r.drawExterior(wall, shifted);
    assert(!r.endExteriorPlan() && !indexed && !expanded);
    assert(!r.numRuns_ && !r.numClipped_ && r.scratchUsed_ == 65536 - 96);
    assert(r.scratch_[r.scratchUsed_ - 1] == 0x5a);
    r.endWorld();
    for (int sign : {-1, 1}) {
        r.beginWorld(r.topLeft(), FVec3_New(11.03120f,.3f,5), {}, 1, sign);
        if (sign < 0) {
            r.scratchUsed_ = 65536 - 96;
            r.beginExteriorPlan();
            r.drawExterior(wall, world);
            assert(r.endExteriorPlan() && r.scratchUsed_ == 65536);
        }
        indexed = expanded = 0;
        r.drawExterior(wall, world);
        assert(!indexed && expanded == 6 && !r.stats().modelsSkipped);
        r.endWorld();
    }
    cog.unloadExterior();
    r.shutdown();
}
