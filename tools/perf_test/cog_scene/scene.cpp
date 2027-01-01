// Draw Cog streets and floors with the production renderer, building and floor
// code, and check the pictures: no two coplanar surfaces trade pixels, blended
// street cards stay in front of a facade, every eye gets this frame's doors, and
// a floor change never leaves the scene empty.
//   scene <work dir> [<data dir>]
// Without a data directory only the synthetic street and floors run.
#include "prefix.h"
#include "picture.h"

#include <cassert>
#include <array>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

#define private public
#include "render/renderer.h"
#include "world/cog_buildings.h"
#include "world/cog_interior.h"
#undef private
#include "core/log.h"
#include "core/memory.h"
#include "render/quality.h"
#include "world/elevator_pose.h"

using namespace tt;
using render::Batch;
using render::Model;
using world::CogBuildings;

// ---- platform ----
static bool linearHeld;
static unsigned linearTakes;
void tt::mem::linearLock() {
    assert(!linearHeld && "LinearGuard is not recursive: this deadlocks on the console");
    linearHeld = true;
    ++linearTakes;
}
void tt::mem::linearUnlock() { assert(linearHeld); linearHeld = false; }
void tt::log::write(const char*, ...) {}
void* linearAlloc(size_t n) { return malloc(n); }
void linearFree(void* p) { free(p); }
u64 osGetTime() { return 0; }

// Each ticket is ready on its third poll, like a short card read.
struct Ticket { std::string path; int polls = 0; bool used = false; };
static Ticket tickets[64];
static bool stalled;
namespace tt::world {
bool AssetLoader::available() { return true; }
LoadTicket AssetLoader::requestModel(const char* path) {
    for (u32 i = 0; i < 64; ++i)
        if (!tickets[i].used) {
            tickets[i] = {path, 0, true};
            return i + 1;
        }
    return 0;
}
LoadTicket AssetLoader::requestAnim(const char*) { std::abort(); }
LoadStatus AssetLoader::poll(LoadTicket t) {
    return !stalled && ++tickets[t - 1].polls >= 3 ? LoadStatus::Ready : LoadStatus::Pending;
}
bool AssetLoader::takeModel(LoadTicket t, Model& dst) {
    tickets[t - 1].used = false;
    return dst.load(tickets[t - 1].path.c_str());
}
bool AssetLoader::takeAnim(LoadTicket, render::Anim&) { std::abort(); }
void AssetLoader::cancel(LoadTicket t) { tickets[t - 1].used = false; }
CollisionWorld::~CollisionWorld() {}
void CollisionWorld::unload() {}
bool CollisionWorld::load(const char*) { return false; }
} // namespace tt::world
render::Anim::~Anim() {}
bool render::Anim::load(const char*) { std::abort(); }
void render::Anim::unload() {}

// ---- synthetic assets ----
struct Quad { float at[3], u[3], v[3]; }; // corner and edges, front = u x v
struct Part { std::vector<Quad> quads; u8 blend = 0, layer = 0; };
static std::string dataDir = "sdmc:/3ds/toontown3ds/data/";

static void writeModel(const std::string& name, const std::vector<Part>& parts, bool badTexture = false) {
    std::vector<std::array<float, 3>> points;
    std::vector<Batch> batches;
    std::vector<u16> indices;
    for (const Part& part : parts) {
        Batch b{};
        b.texture = 0xffff;
        b.blend = part.blend;
        b.layer = part.layer;
        b.firstVertex = u32(points.size());
        b.firstIndex = u32(indices.size());
        u16 local = 0;
        for (const Quad& q : part.quads) {
            for (int c = 0; c < 4; ++c) {
                std::array<float, 3> p;
                for (int k = 0; k < 3; ++k) p[k] = q.at[k] + (c & 1 ? q.u[k] : 0) + (c & 2 ? q.v[k] : 0);
                points.push_back(p);
            }
            for (int i : {0, 1, 3, 0, 3, 2}) indices.push_back(u16(local + i));
            local += 4;
        }
        b.numVertices = u32(points.size()) - b.firstVertex;
        b.numIndices = u32(indices.size()) - b.firstIndex;
        batches.push_back(b);
    }
    float lo[3], hi[3], scale[3], offset[3];
    for (int k = 0; k < 3; ++k) {
        lo[k] = hi[k] = points[0][k];
        for (const auto& p : points) lo[k] = std::fmin(lo[k], p[k]), hi[k] = std::fmax(hi[k], p[k]);
        offset[k] = (lo[k] + hi[k]) / 2;
        scale[k] = hi[k] > lo[k] ? (hi[k] - lo[k]) / 65534 : 1;
    }
    FILE* f = fopen((dataDir + name).c_str(), "wb");
    assert(f);
    const u16 numTextures = badTexture, numBatches = u16(batches.size()), version = 1, flags = 0;
    const u32 nv = u32(points.size()), ni = u32(indices.size());
    const u32 textures = 64, table = textures + 48 * numTextures, verts = table + 24 * numBatches,
              index = verts + 16 * nv, reserved = 0;
    fwrite("TTM1", 4, 1, f);
    fwrite(&version, 2, 1, f); fwrite(&flags, 2, 1, f); fwrite(&numTextures, 2, 1, f); fwrite(&numBatches, 2, 1, f);
    fwrite(&nv, 4, 1, f); fwrite(&ni, 4, 1, f); fwrite(scale, 4, 3, f); fwrite(offset, 4, 3, f);
    for (u32 v : {textures, table, verts, index, reserved}) fwrite(&v, 4, 1, f);
    if (badTexture) {
        render::TexEntry t{};
        t.width = t.height = 8;
        t.format = 1;
        t.mipLevels = 1;
        t.dataOffset = index + 2 * ni;
        t.dataSize = 64; // an 8 x 8 RGB8 level is 192
        fwrite(&t, sizeof(t), 1, f);
    }
    fwrite(batches.data(), sizeof(Batch), batches.size(), f);
    for (const auto& p : points) {
        int16_t v[8] = {};
        for (int k = 0; k < 3; ++k) v[k] = int16_t(lrintf((p[k] - offset[k]) / scale[k]));
        v[6] = v[7] = -1;
        fwrite(v, 16, 1, f);
    }
    fwrite(indices.data(), 2, indices.size(), f);
    if (badTexture) {
        const char texels[64] = {};
        fwrite(texels, 64, 1, f);
    }
    fclose(f);
}

static Quad front(float x0, float x1, float y, float z0, float z1) { // faces -Y
    return {{x0, y, z0}, {x1 - x0, 0, 0}, {0, 0, z1 - z0}};
}
static Quad ground(float x0, float x1, float y0, float y1, float z) {
    return {{x0, y0, z}, {x1 - x0, 0, 0}, {0, y1 - y0, 0}};
}

static void identityRows(float* rows, float x = 0, float y = 0, float z = 0) {
    const float r[12] = {1, 0, 0, 0, 1, 0, 0, 0, 1, x, y, z};
    memcpy(rows, r, sizeof(r));
}

constexpr u32 kStreet = 2100;
static void writeAssets() {
    for (const char* d : {"sdmc:", "sdmc:/3ds", "sdmc:/3ds/toontown3ds", "sdmc:/3ds/toontown3ds/data",
                          "sdmc:/3ds/toontown3ds/data/cogbldg", "sdmc:/3ds/toontown3ds/data/zones"})
        mkdir(d, 0755);
    // The cab's planes as in elevator.bam: jamb and kick plates at y 0.8, the
    // light panel at 0.53, the back wall 0.01 behind the icon.
    writeModel("cogbldg/elevator_cab.ttm",
               {{{front(-8, -6.9f, .5f, 0, 11), front(6.9f, 8, .5f, 0, 11)}},
                {{front(-5.856f, -4, .8f, .05f, .746f), front(4, 5.855f, .8f, .05f, .746f)}},
                {{front(-6.84f, -4, .8f, 0, 9), front(4, 6.84f, .8f, 0, 9), front(-6.84f, 6.84f, .8f, 9, 10.16f)}},
                {{front(-4, 4, 6.8f, 0, 9), ground(-4, 4, .8f, 6.8f, 0)}},
                {{front(-4, 4, .8f, 0, .1f)}},
                {{front(-2.38f, 2.38f, .53f, 9.05f, 10.12f)}, render::kBlendAlphaTest}});
    for (int i = 0; i < 5; ++i) {
        const float x = -1.88f + .813f * float(i);
        writeModel("cogbldg/elevator_floor_light_" + std::to_string(i + 1) + ".ttm",
                   {{{front(x, x + .51f, .53f, 9.36f, 9.87f)}, render::kBlendAlphaTest}});
    }
    writeModel("cogbldg/elevator_left-door.ttm", {{{front(-7.5f, -3.5f, 1.05f, 0, 9)}}});
    writeModel("cogbldg/elevator_right-door.ttm", {{{front(3.5f, 7.5f, 1.05f, 0, 9)}}});
    writeModel("cogbldg/suit_door.ttm",
               {{{front(-2.5f, -2, 0, 0, 8.5f), front(2, 2.5f, 0, 0, 8.5f), front(-2, 2, 0, 8, 8.5f)}},
                {{front(-2, 2, 0, 0, 8)}}});
    for (char d : std::string("clms")) {
        writeModel(std::string("cogbldg/cog_icon_") + d + ".ttm",
                   {{{front(-1.6f, 1.6f, 6.79f, 5.2f, 8.4f)}, render::kBlendAlphaTest}});
        writeModel(std::string("cogbldg/suit_landmark_") + d + ".ttm",
                   {{{front(-14, -8, 0, 0, 30), front(8, 14, 0, 0, 30), front(-8, 8, 0, 11, 30)}}});
    }
    for (int w = 0; w < 10; ++w) writeModel("cogbldg/suit_wall_" + std::to_string(w) + ".ttm", {{{front(0, 1, 0, 0, 1)}}});
    for (int m = 0; m < 3; ++m) writeModel("cogbldg/floor_" + std::to_string(m) + ".ttm", {{{ground(-20, 20, -45, 45, -.03f)}}});

    FILE* f = fopen((dataDir + "cogbldg/suit_exterior.bin").c_str(), "wb");
    const u16 one = 1, four = 4;
    fwrite("TCX1", 4, 1, f); fwrite(&one, 2, 1, f); fwrite(&four, 2, 1, f);
    float rows[12];
    identityRows(rows);
    for (int i = 0; i < 8; ++i) fwrite(rows, 48, 1, f);
    fclose(f);

    // One block: a landmark and flats that run into each other, as block 2 of
    // Loopy Lane. Two have doors, one under a neighbour's wall.
    struct { float x, w; u8 wall, door; } flats[] = {
        {14, 20, 1, 1}, {24, 20, 9, 1}, {29, 15, 3, 0}, {44, 10, 4, 1}, {-34, 20, 0, 0}, {-34, 20, 2, 0}};
    f = fopen((dataDir + "zones/2100.tsb").c_str(), "wb");
    const u16 two = 2, head[6] = {7, 0, 6, 0, 0, 0};
    fwrite("TSB1", 4, 1, f); fwrite(&two, 2, 1, f); fwrite(&one, 2, 1, f);
    fwrite(head, sizeof(head), 1, f);
    fwrite(rows, 48, 1, f);
    const float lo[3] = {-40, -1, 0}, hi[3] = {60, 20, 40};
    fwrite(lo, 12, 1, f); fwrite(hi, 12, 1, f);
    for (const auto& flat : flats) {
        identityRows(rows, flat.x);
        rows[0] = flat.w;
        rows[8] = 20;
        const u8 tail[4] = {flat.wall, flat.door, 0, 0};
        fwrite(rows, 48, 1, f);
        fwrite(tail, 4, 1, f);
    }
    fclose(f);
}

// ---- checks ----
static render::Renderer renderer;
static net::Client client;

static void look(const float* eye, const float* at, int eyeSign = 0) {
    renderer.beginWorld(renderer.topLeft(), FVec3_New(eye[0], eye[1], eye[2]), FVec3_New(at[0], at[1], at[2]),
                        eyeSign ? 1.0f : 0.0f, eyeSign);
}

static void checkDepthState() {
    for (const Submitted& s : submitted) {
        assert(s.state.test && s.state.func == GPU_GREATER && s.state.scale == -1.0f);
        assert(s.state.offset >= 0);
    }
}

static void own(CogBuildings& cog, int slot, u32 block, net::CogBuildingState state, char track, const char* elevator,
                u32 start) {
    auto& b = client.cogBuildings_[slot];
    b = {};
    b.active = b.tickSynced = true;
    b.doId = 100 + u32(slot);
    b.block = block;
    b.state = state;
    b.track = int8_t(track);
    b.numFloors = 5;
    b.stateTick = 1;
    auto& e = client.cogElevators_[slot];
    e = {};
    e.active = true;
    e.doId = 500 + u32(slot);
    e.buildingDoId = b.doId;
    e.floor = 2;
    e.stateStartMs = start;
    strcpy(e.state, elevator);
    for (int i = 0; i < 60; ++i) cog.pumpAssets(client, start);
    assert(!cog.loading());
}

static bool near(float a, float b) { return std::fabs(a - b) < 1e-3f; }

static void street() {
    CogBuildings cog;
    cog.zone_ = kStreet;
    cog.loadExterior(kStreet, nullptr);
    assert(cog.numBlocks_ == 1);
    own(cog, 0, 7, net::CogBuildingState::Suit, 'c', "waitEmpty", 1000);
    assert(cog.numHidden_ == 1);

    // Sweep the walk past the building at every quality profile. The camera
    // moves by less than a pixel between some frames: a fight would flicker.
    Contest total;
    unsigned frames = 0;
    for (int profile = 0; profile < 3; ++profile) {
        render::setActiveQuality(profile == 1, profile == 2);
        renderer.setFarPlane(0);
        for (float distance : {9.f, 9.02f, 24.f, 24.03f, 60.f, 60.1f, 110.f, 180.f})
            for (float side : {-30.f, -12.f, 0.f, 0.01f, 25.f, 40.f}) {
                const float eye[3] = {side, -distance, 4.5f}, at[3] = {side * .6f + 4, 0, 7};
                look(eye, at);
                cog.drawFacades(renderer, client, 5000);
                checkDepthState();
                contest(total);
                ++frames;
            }
    }
    printf("street: %u frames, %u contested pixels, %u lost, closest surfaces %.3f\n", frames, total.pixels, total.lost,
           total.closest);
    assert(total.pixels > 100000 && !total.lost);

    // Every door stands in front of the walls it crosses.
    render::setActiveQuality(false);
    const float eye[3] = {34, -40, 5}, at[3] = {34, 0, 7};
    look(eye, at);
    cog.drawFacades(renderer, client, 5000);
    unsigned door = 0, wall = 0;
    for (int i = 0; i < kWide * kHigh; ++i) {
        if (winner[i] < 0) continue;
        bool crossing = false;
        for (const Surface& s : surfaces[i]) crossing |= submitted[s.draw].vertices == cog.suitDoor_.vertices();
        if (!crossing) continue;
        ++(submitted[surfaces[i][size_t(winner[i])].draw].vertices == cog.suitDoor_.vertices() ? door : wall);
    }
    assert(door > 500 && !wall);

    // A lit floor light replaces its lamp on the panel behind it.
    const float close[3] = {0, -14, 8}, panel[3] = {0, 0, 9};
    look(close, panel);
    cog.drawFacades(renderer, client, 5000);
    unsigned light = 0, lost = 0, lastLight = 0;
    for (int i = 0; i < kWide * kHigh; ++i) for (const Surface& s : surfaces[i]) for (const Model& m : cog.lights_) {
        if (submitted[s.draw].vertices != m.vertices()) continue;
        lastLight = s.draw;
        ++(surfaces[i][size_t(winner[i])].draw == s.draw ? light : lost);
    }
    assert(light > 50 && !lost && lastLight);

    // The street's blended pass follows the facades. A glow card in front of
    // the wall must survive, and one behind it must not show.
    Model card;
    writeModel("card.ttm", {{{front(-4, 4, -6, 1, 9)}, render::kBlendAlpha}});
    assert(card.load((dataDir + "card.ttm").c_str()));
    C3D_Mtx place;
    Mtx_Identity(&place);
    for (bool behind : {false, true}) {
        look(eye, at);
        cog.drawFacades(renderer, client, 5000);
        const int glow = int(submitted.size());
        Mtx_Identity(&place);
        Mtx_Translate(&place, 34, behind ? 12 : 0, 0, true);
        renderer.drawModel(card, place);
        unsigned visible = 0;
        for (int p : shown) visible += p == glow;
        assert(behind ? !visible : visible > 500);
    }

    // Both eyes upload this frame's doors. The next frame's have moved on.
    auto& elevator = client.cogElevators_[0];
    strcpy(elevator.state, "opening");
    float last = 99;
    for (u32 now = 1000; now <= 3200; now += 100) {
        cog.pumpAssets(client, now);
        const float open = world::elevatorOpen("opening", 1000, now);
        for (int sign : {-1, 1}) {
            const unsigned uploads = matrixUploads;
            renderer.resetStats();
            look(close, panel, sign);
            cog.drawFacades(renderer, client, now);
            assert(matrixUploads - uploads == renderer.stats().modelsDrawn);
            bool found[2] = {};
            for (const Submitted& s : submitted) for (int leaf = 0; leaf < 2; ++leaf) {
                const Model& m = leaf ? cog.rightDoor_ : cog.leftDoor_;
                if (s.vertices != m.vertices()) continue;
                found[leaf] = true;
                // The view's first axis is world X here, so the uploaded
                // translation is the leaf's centre relative to the eye.
                const float x = s.modelView.r[0].w;
                assert(near(x, m.posOffset()[0] + (leaf ? -3.5f : 3.5f) * (1 - open)));
                if (leaf || sign > 0) continue;
                assert(now == 1000 || (open < 1 ? x < last : x <= last));
                last = x;
            }
            assert(found[0] && found[1]);
        }
    }

    // An unchanged street rebuilds nothing: same mask, same owners, no uploads.
    const auto revision = cog.hideRevision_;
    const unsigned takes = linearTakes;
    for (int i = 0; i < 200; ++i) cog.pumpAssets(client, 4000 + u32(i));
    assert(cog.hideRevision_ == revision && linearTakes == takes && !cog.loading());

    // A new owner's skin is still streaming: the old one draws every frame.
    client.cogBuildings_[0].track = 'l';
    stalled = true;
    for (int i = 0; i < 20; ++i) {
        cog.pumpAssets(client, 5000);
        look(eye, at);
        cog.drawFacades(renderer, client, 5000);
        assert(cog.loading() && cog.numHidden_ == 1 && !submitted.empty());
    }
    stalled = false;
    for (int i = 0; i < 60; ++i) {
        cog.pumpAssets(client, 5000);
        look(eye, at);
        cog.drawFacades(renderer, client, 5000);
        assert(cog.numHidden_ == 1 && !submitted.empty());
    }
    assert(cog.hiddenDept_[0] == 1);
    client.cogBuildings_[0] = {};
    client.cogElevators_[0] = {};
    cog.unloadExterior();
}

static void floors() {
    world::CogInterior room;
    net::CogInterior server;
    server.doId = 100;
    server.numFloors = 4;
    room.metadataLoaded_ = true;
    for (auto& anchors : room.anchorTable_) {
        anchors[0] = {0, -40, 0, 180, true};
        anchors[1] = {0, 40, 0, 0, true};
    }
    auto state = [&](const char* name) {
        strcpy(server.state, name);
        server.stateStartMs += 10000;
        room.syncFloor(&server, 0);
    };
    const float inside[3] = {0, 20, 5}, at[3] = {0, 40, 7};
    Contest total;
    auto frame = [&] {
        room.pumpAssets();
        look(inside, at);
        room.draw(renderer, server.stateStartMs + 100);
        checkDepthState();
        contest(total);
        return submitted.size();
    };
    state("Elevator");
    // Nothing, then the complete floor. Never one piece at a time.
    size_t complete = 0;
    unsigned waited = 0;
    for (int i = 0; i < 40; ++i) {
        const size_t draws = frame();
        assert(!draws == room.loadingAssets());
        if (!draws) {
            assert(!complete);
            ++waited;
            continue;
        }
        if (!complete) complete = draws;
        assert(draws == complete);
    }
    assert(waited && complete >= 10);
    for (int floor = 1; floor < 4; ++floor) {
        state("Battle");
        for (int i = 0; i < 20; ++i) assert(frame() == complete);
        state("Elevator");
        assert(room.floor_ == floor);
        for (int i = 0; i < 20; ++i) {
            assert(frame() == complete);
            unsigned shells = 0;
            for (const Submitted& s : submitted) for (int m = 0; m < 3; ++m) {
                if (s.vertices != room.rooms_[m].vertices()) continue;
                assert(m == world::CogInterior::layoutFor(floor, 4));
                ++shells;
            }
            assert(shells == 1);
        }
    }
    printf("floors: first floor after %u frames, %u contested pixels, %u lost\n", waited, total.pixels, total.lost);
    assert(total.pixels > 1000 && !total.lost);
    u32 bytes = 0;
    for (const Model& m : room.rooms_) bytes += m.linearBytes();
    assert(bytes <= 256 * 1024);
    const unsigned syncs = frameSyncs;
    room.shutdown();
    assert(frameSyncs == syncs + 1 && !room.rooms_[0].loaded() && !room.rooms_[2].loaded());
}

// A texture entry that does not match its format fails the upload. The cleanup
// used to take the linear lock twice.
static void failedUpload() {
    writeModel("bad.ttm", {{{front(0, 1, 0, 0, 1)}}}, true);
    FILE* f = fopen((dataDir + "bad.ttm").c_str(), "rb");
    fseek(f, 0, SEEK_END);
    const u32 size = u32(ftell(f));
    render::ModelStaging job;
    assert(job.read(f, 0, size, nullptr));
    fclose(f);
    Model model;
    auto result = render::ModelStaging::Result::Pending;
    for (int i = 0; i < 100 && result == render::ModelStaging::Result::Pending; ++i) result = job.pump(model, 10000);
    assert(result == render::ModelStaging::Result::Error && !model.loaded() && !linearHeld);
    assert(!model.load((dataDir + "bad.ttm").c_str()) && !model.loaded() && !linearHeld);
    puts("failed upload: cleaned up with the lock taken once at a time");
}

// Every shipped street, when a full bake is present.
static void shipped(const std::string& data) {
    dataDir = data + "/";
    unsigned streets = 0, blocks = 0, frames = 0;
    Contest total;
    for (u32 zone : {1100, 1200, 1300, 2100, 2200, 2300, 3100, 3200, 3300, 4100, 4200, 4300, 5100, 5200, 5300, 9100, 9200}) {
        CogBuildings cog;
        cog.zone_ = zone;
        cog.loadExterior(zone, nullptr);
        assert(cog.numBlocks_);
        ++streets;
        for (int i = 0; i < cog.numBlocks_; ++i) {
            const auto& block = cog.blocks_[i];
            own(cog, 0, block.block, net::CogBuildingState::Suit, "clms"[i % 4], "waitEmpty", 1000);
            assert(cog.numHidden_ == 1);
            ++blocks;
            // Stand on the street in front of each overlapping facade piece.
            for (int j = 0; j < block.numFlats; j += 3) {
                const float* r = cog.flats_[block.firstFlat + j].rows;
                float n[3] = {r[1] * r[8] - r[2] * r[7], r[2] * r[6] - r[0] * r[8], 0};
                const float len = std::sqrt(n[0] * n[0] + n[1] * n[1]);
                const float back = (j % 2 ? 22.f : 70.f) / len;
                const float at[3] = {r[9] + r[0] * .5f, r[10] + r[1] * .5f, r[11] + 8};
                const float eye[3] = {at[0] + n[0] * back + r[0] * .2f, at[1] + n[1] * back + r[1] * .2f, r[11] + 4.5f};
                look(eye, at);
                cog.drawFacades(renderer, client, 5000);
                Contest view;
                contest(view);
                if (view.lost)
                    printf("zone %u block %u flat %d: %u of %u lost, %.4f apart\n", zone, block.block, j, view.lost,
                           view.pixels, view.closest);
                total.pixels += view.pixels;
                total.lost += view.lost;
                ++frames;
            }
        }
        cog.unloadExterior();
    }
    printf("shipped: %u streets, %u blocks, %u frames, %u contested pixels, %u lost\n", streets, blocks, frames,
           total.pixels, total.lost);
    assert(!total.lost);
}

int main(int argc, char** argv) {
    assert(argc >= 2 && !chdir(argv[1]));
    setvbuf(stdout, nullptr, _IOLBF, 0);
    assert(renderer.init());
    writeAssets();
    failedUpload();
    street();
    floors();
    if (argc > 2) {
        // The production code reads fixed SD paths: point them at the bake.
        assert(!rename("sdmc:/3ds/toontown3ds/data", "synthetic") && !symlink(argv[2], "sdmc:/3ds/toontown3ds/data"));
        shipped("sdmc:/3ds/toontown3ds/data");
    } else {
        puts("SKIP shipped streets: no data directory given");
    }
    renderer.shutdown();
    puts("PASS Cog street and floor pictures");
}
