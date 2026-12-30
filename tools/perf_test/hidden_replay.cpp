// Run with tools/perf_test/hidden_replay.sh <data>/zones/*.tsb
// Without files only the synthetic ownership checks run.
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

u64 osGetTime() { return 0; }
namespace tt::world {
bool AssetLoader::available() { return true; }
LoadStatus AssetLoader::poll(LoadTicket) { return LoadStatus::Pending; }
bool AssetLoader::takeModel(LoadTicket, render::Model&) { std::abort(); }
bool AssetLoader::takeAnim(LoadTicket, render::Anim&) { std::abort(); }
LoadTicket AssetLoader::requestModel(const char*) { return 0; }
LoadTicket AssetLoader::requestAnim(const char*) { std::abort(); }
}
bool tt::render::Anim::load(const char*) { std::abort(); }
void tt::render::Anim::unload() { std::abort(); }

// Exercise real publication with synthetic resident meshes. Stub only the
// asset worker and GPU. A pending ticket stays pending for the whole step.
static void handover() {
    static tt::net::Client client;
    using State = tt::net::CogBuildingState;
    CogBuildings cog;
    CogBuildings::Block blocks[CogBuildings::kMaxAnchors]{};
    cog.blocks_ = blocks;
    cog.numBlocks_ = CogBuildings::kMaxAnchors;
    cog.exteriorOk_ = true;
    cog.triedModels_ = ~0u;
    for (auto model : {&cog.cab_, &cog.leftDoor_, &cog.rightDoor_, &cog.landmarks_[0], &cog.landmarks_[1], &cog.cogdoShell_})
        model->vertices_ = malloc(4);
    const uint32_t start = UINT32_MAX - 123;
    for (int i = 0; i < 49; ++i) {
        blocks[i].block = i + 1;
        auto& b = client.cogBuildings_[i];
        b.active = true;
        b.doId = 200 + i;
        b.block = i + 1;
        b.state = State::Suit;
        b.track = 'c';
        b.stateStartMs = start;
        b.stateTick = 100;
        b.tickSynced = true;
    }
    blocks[49].block = 65535;
    cog.indexBlocks();
    assert(cog.findBlock(65535) == &blocks[49] && !cog.findBlock(65534) && !cog.findBlock(99));
    cog.pumpAssets(client, start + 200);
    assert(cog.numHidden_ == 49);
    const auto stamp = std::clock();
    for (int i = 0; i < 10000; ++i) cog.pumpAssets(client, start + 200);
    printf("49 blocks: %.3f us/pump\n", (std::clock()-stamp) * 100.0 / CLOCKS_PER_SEC);
    auto& old = client.cogBuildings_[0];
    auto& next = client.cogBuildings_[49];
    next = old;
    next.doId = 450;
    next.track = 'l';
    next.stateStartMs += 200;
    next.stateTick += 20;
    cog.pumpAssets(client, start + 200);
    assert(cog.numHidden_ == 49 && cog.visibleSlots_[0] == 49 && cog.hiddenDept_[0] == 1);
    const auto revision = cog.hideRevision_;
    std::swap(old, next);
    cog.pumpAssets(client, start + 200);
    assert(cog.numHidden_ == 49 && cog.visibleSlots_[0] == 0 && cog.hiddenDept_[0] == 1);
    assert(cog.hideRevision_ == revision);
    std::swap(old, next);
    next.stateStartMs = start;
    next.stateTick = 100;
    cog.pumpAssets(client, start);
    assert(cog.visibleSlots_[0] == 49 && cog.hideRevision_ == revision);
    next.state = State::Toon;
    cog.pumpAssets(client, start);
    assert(cog.numHidden_ == 48 && !cog.blockOwned(client, 1, start));
    for (bool office : {false, true}) {
        next.state = office ? State::Cogdo : State::BecomingSuit;
        next.cogdoDrop = office;
        // A cold sign request must start before the handoff. Simulate a
        // delayed worker, then settle it and replay the exact boundary.
        cog.triedModels_ &= ~(1u << 8);
        cog.pumpAssets(client, start);
        assert(cog.numHidden_ == 48 && cog.exteriorModels_.pending(&cog.signs_));
        cog.pumpAssets(client, start + 6800);
        assert(cog.numHidden_ == 48);
        cog.exteriorModels_.clear();
        cog.pumpAssets(client, start + 6799);
        assert(cog.numHidden_ == 48 && !cog.blockOwned(client, 1, start + 6799));
        cog.pumpAssets(client, start + 6800);
        assert(cog.numHidden_ == 49 && cog.blockOwned(client, 1, start + 6800));
        assert(cog.hiddenDept_[0] == (office ? CogBuildings::kFieldOffice : 1));
    }
    next.cogdoDrop = false;
    old.active = false;
    next.state = State::Other;
    next.suitVictory = true;
    cog.pumpAssets(client, start + 200);
    assert(cog.numHidden_ == 49 && cog.blockOwned(client, 1, start + 200));
    next.suitVictory = false;
    for (auto state : {State::BecomingToon, State::BecomingToonFromCogdo}) {
        next.state = state;
        for (bool run : {false, true}) {
            next.victoryRun = run;
            const uint32_t end = start + (run ? 7000 : 6000);
            cog.pumpAssets(client, end - 1);
            assert(cog.numHidden_ == 49 && cog.blockOwned(client, 1, end - 1));
            assert(cog.hiddenDept_[0] == (state == State::BecomingToon ? 1 : CogBuildings::kFieldOffice));
            cog.pumpAssets(client, end);
            assert(cog.numHidden_ == 48 && !cog.blockOwned(client, 1, end));
        }
    }
    next.state = State::Suit;
    next.track = 'm'; // missing landmark
    cog.pumpAssets(client, start);
    assert(cog.numHidden_ == 48);
    // An unrelated pending batch may not resurrect an old block.
    cog.exteriorModels_.load(cog.icons_[0], "pending");
    client.cogBuildings_[1].active = false;
    cog.pumpAssets(client, start);
    assert(cog.numHidden_ == 47);
    cog.exteriorModels_.clear();
    cog.blocks_ = nullptr;
    cog.numBlocks_ = 0;
}
void Mtx_Identity(C3D_Mtx* m) { *m = {}; }

struct Sent : tt::net::Transport {
    unsigned count = 0;
    uint32_t doId = 0;
    void connect(const char*, uint16_t) override {}
    void disconnect() override {}
    Status status() const override { return Status::Connected; }
    uint32_t session() const override { return 1; }
    const char* lastError() const override { return ""; }
    bool sendMessage(const uint8_t* body, uint32_t len) override {
        assert(len >= 8);
        memcpy(&doId, body + 2, 4);
        ++count;
        return true;
    }
    int recvMessage(uint8_t*, uint32_t) override { return 0; }
    void setHeartbeat(bool) override {}
};

// Boarding, countdowns and the storefront door must follow the facade on screen,
// while a replaced building and its elevator are still in our interest.
static void interaction() {
    static tt::net::Client client;
    Sent wire;
    client.transport_ = &wire;
    client.state_ = tt::net::State::InZone;
    client.avatarId_ = 44;
    using State = tt::net::CogBuildingState;
    CogBuildings cog;
    CogBuildings::Block block{};
    block.block = 7;
    for (int i : {0, 4, 8}) {
        block.landmark[i] = 1;
        for (auto& door : cog.doorOrigin_) door[i] = 1;
    }
    cog.doorOrigin_[0][9] = 10; // c, l and m cabs stand apart
    cog.doorOrigin_[1][9] = 30;
    cog.doorOrigin_[2][9] = 50;
    cog.cogdoDoor_[0] = 70;
    cog.blocks_ = &block;
    cog.numBlocks_ = 1;
    cog.exteriorOk_ = true;
    cog.triedModels_ = ~0u;
    cog.indexBlocks();
    for (auto model : {&cog.cab_, &cog.leftDoor_, &cog.rightDoor_, &cog.landmarks_[0], &cog.landmarks_[1], &cog.cogdoShell_})
        model->vertices_ = malloc(4);
    uint32_t now = UINT32_MAX - 9000;
    auto building = [&](int slot, uint32_t id, State state, char track, uint32_t tick) -> auto& {
        auto& b = client.cogBuildings_[slot];
        b = {};
        b.active = b.tickSynced = true;
        b.doId = id;
        b.block = 7;
        b.state = state;
        b.track = track;
        b.stateTick = tick;
        b.stateStartMs = now;
        auto& e = client.cogElevators_[slot];
        e = {};
        e.active = true;
        e.doId = id + 100;
        e.buildingDoId = id;
        strcpy(e.state, "waitCountdown");
        return b;
    };
    // Stand in each possible cab. Returns the elevator asked, 0 for none.
    auto board = [&] {
        uint32_t asked = 0;
        for (float x : {10.f, 30.f, 50.f, 70.f}) {
            cog.requestedElevator_ = 0;
            const unsigned before = wire.count;
            cog.update(client, x, 0, 0, now);
            if (wire.count == before) continue;
            assert(wire.count == before + 1 && !asked);
            asked = wire.doId;
        }
        return asked;
    };
    // The x of the only clock shown, -1 for none.
    auto clock = [&] {
        float x = -1, rows[12];
        for (int n = 0; n < 2; ++n) {
            if (!client.cogElevators_[n].active || !cog.elevatorRows(client, client.cogElevators_[n], now, rows)) continue;
            assert(x == -1);
            x = rows[9];
        }
        assert(cog.hasCountdown(client) == (x != -1));
        return x;
    };
    auto unavailable = [&](bool expected) {
        cog.popMessage();
        now += 2000; // a new visit to the door
        assert(cog.closesDoor(client, 7, now) && !cog.popMessage());
        assert(cog.closesDoor(client, 7, now + 249) && !cog.popMessage());
        assert(cog.closesDoor(client, 7, now + 250) && !!cog.popMessage() == expected);
        assert(cog.closesDoor(client, 7, now + 900) && !cog.popMessage()); // once per visit
    };
    auto pending = [&] { cog.triedModels_ &= ~(1u << 8); };
    building(0, 200, State::Suit, 'c', 100);
    assert(clock() == -1 && !board()); // no facade published yet
    cog.pumpAssets(client, now);
    assert(clock() == 10 && board() == 300);
    unavailable(false);

    // A newer Toon owner restores the door. The old elevator is still active.
    building(1, 450, State::Toon, 'c', 120);
    client.cogElevators_[1].active = false;
    assert(clock() == -1 && !board() && !client.sendCogElevatorBoard(300));
    cog.pumpAssets(client, now);
    assert(!cog.numHidden_ && clock() == -1 && !board());
    assert(!cog.closesDoor(client, 7, now));

    // Two Cog owners with live elevators, in both slot orders. Until the new
    // skin is ready the old one stays, with no cab to board on either.
    for (bool swapped : {false, true}) {
        client.cogBuildings_[1].active = client.cogElevators_[1].active = false;
        building(0, 200, State::Suit, 'c', 100);
        cog.pumpAssets(client, now);
        assert(clock() == 10);
        building(1, 450, State::Suit, 'l', 120);
        if (swapped) {
            std::swap(client.cogBuildings_[0], client.cogBuildings_[1]);
            std::swap(client.cogElevators_[0], client.cogElevators_[1]);
        }
        pending();
        cog.pumpAssets(client, now);
        assert(cog.loading() && cog.numHidden_ == 1 && cog.hiddenDept_[0] == 0);
        assert(clock() == -1 && !board());
        unavailable(true);
        cog.exteriorModels_.clear();
        cog.pumpAssets(client, now);
        assert(clock() == 30 && board() == 550);
        assert(!client.sendCogElevatorBoard(300) && client.sendCogElevatorBoard(550));
        unavailable(false);
    }

    // The drop has ended but the replacement is not ready: still the Toon mesh.
    client.cogElevators_[0].active = client.cogBuildings_[0].active = false;
    for (bool office : {false, true}) {
        auto& b = building(1, 450, office ? State::Cogdo : State::BecomingSuit, 'l', 140);
        b.cogdoDrop = office;
        b.stateStartMs = now - 6800;
        cog.numHidden_ = 0;
        pending();
        cog.pumpAssets(client, now);
        assert(cog.loading() && !cog.numHidden_ && clock() == -1 && !board());
        unavailable(true);
        cog.exteriorModels_.clear();
        cog.pumpAssets(client, now);
        assert(cog.numHidden_ == 1 && clock() == -1 && !board()); // no cab until the drop state ends
        unavailable(false);
        b.state = office ? State::Cogdo : State::Suit;
        b.cogdoDrop = false;
        cog.pumpAssets(client, now);
        assert(clock() == (office ? 70 : 30) && board() == 550);
    }

    // A landmark that failed to load never becomes boardable.
    building(1, 450, State::Suit, 'm', 160);
    cog.pumpAssets(client, now);
    assert(!cog.numHidden_ && clock() == -1 && !board());
    unavailable(true);
    client.transport_ = nullptr;
    cog.blocks_ = nullptr;
    cog.numBlocks_ = 0;
    puts("PASS cab ownership, pending and missing facades, clocks and closed doors");
}

int main(int argc, char** argv) {
    handover();
    interaction();
    if (argc < 2) {
        puts("SKIP street masks: no .tsb files given");
        return 0;
    }
    for (int i = 1; i < argc; ++i) street(argv[i]);
    printf("%d street files, %u near + %u far models, %u cases, %llu triangles, %llu collapsed\n",
           argc - 1, nearModels, farModels, cases, triangles, collapsed);
}
