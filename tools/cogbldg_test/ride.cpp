// Replay a street visit using the client decoder and both place controllers.
#include "../perf_test/exterior_fixture.h"
#define private public
#include "world/cog_interior.h"
#undef private
#include "net/connection.h"
#include "net/msg_types.h"
constexpr unsigned KEY_B = 2;
#include "world/cog_interior.cpp"

using namespace tt;
using namespace tt::net;
namespace suit = tt::dc::DistributedSuitInterior;

void C3D_FrameSync() {}
void Mtx_Translate(C3D_Mtx*, float, float, float, bool) {}
void Mtx_RotateZ(C3D_Mtx*, float, bool) {}

static Model* lamps;
static float brightness[5];
void tt::render::Renderer::drawExterior(Model& model, const C3D_Mtx&) {
    for (int i = 0; i < 5; ++i)
        if (&model == &lamps[i]) brightness[i] = baseTint_[0];
}
void tt::render::Renderer::drawModel(Model& model, const C3D_Mtx& m, const Tints*,
                                     const C3D_Tex* const*, const BatchBounds*) {
    drawExterior(model, m);
}
static void checkLights(const render::Renderer& renderer, int floors, int current) {
    for (int i = 0; i < 5; ++i) {
        assert(brightness[i] == (i >= floors ? 0.0f : i == current ? 1.0f : 0.5f));
        brightness[i] = 0;
    }
    assert(renderer.baseTint_[0] == 1);
}

void Mtx_Identity(C3D_Mtx* m) {
    *m = {};
    m->r[0].x = m->r[1].y = m->r[2].z = m->r[3].w = 1;
}
u64 osGetTime() { return 1; }
namespace tt::world {
PlaceKind placeKind(u32 zone) { assert(zone == 2200); return PlaceKind::Street; }
static std::string paths[5];
bool AssetLoader::available() { return true; }
LoadTicket AssetLoader::requestModel(const char* path) {
    for (unsigned i = 1; i < 5; ++i) {
        if (!paths[i].empty()) continue;
        paths[i] = path;
        return i;
    }
    abort();
}
LoadStatus AssetLoader::poll(LoadTicket) { return LoadStatus::Ready; }
bool AssetLoader::takeModel(LoadTicket t, Model& m) {
    geometry(m, paths[t]);
    paths[t].clear();
    return true;
}
LoadTicket AssetLoader::requestAnim(const char*) { abort(); }
bool AssetLoader::takeAnim(LoadTicket, render::Anim&) { abort(); }
}
bool tt::render::Anim::load(const char*) { abort(); }
void tt::render::Anim::unload() { abort(); }

struct Capture : Transport {
    void connect(const char*, uint16_t) override {}
    void disconnect() override {}
    Status status() const override { return Status::Connected; }
    uint32_t session() const override { return 1; }
    const char* lastError() const override { return ""; }
    int recvMessage(uint8_t*, uint32_t) override { return 0; }
    void setHeartbeat(bool) override {}
    unsigned sent = 0;
    u32 target = 0;
    u16 field = 0;
    bool blocked = false;
    bool sendMessage(const u8* data, u32 len) override {
        if (blocked) return false;
        DatagramReader r(data, len);
        assert(r.u16() == msg::CLIENT_OBJECT_SET_FIELD);
        target = r.u32();
        field = r.u16();
        assert(r.ok() && !r.remaining());
        ++sent;
        return true;
    }
    void expect(u32 object, u16 id) {
        assert(sent == 1 && target == object && field == id);
        sent = 0;
    }
};

static Client client;
static Capture wire;
static world::CogInterior room;
static bool baked;

static void state(const char* name) {
    u8 data[64];
    DatagramWriter w(data, sizeof(data));
    w.string(name);
    w.i16(0);
    DatagramReader r(data, w.size());
    assert(client.handleCogField(r, 71, suit::k_setState));
    assert(r.ok() && !r.remaining());
}

static void ride(int floors) {
    u8 data[64];
    DatagramWriter w(data, sizeof(data));
    w.u32(2704);
    w.u32(2226);
    w.u32(51);
    w.i8(floors);
    w.string("WaitForAllToonsInside");
    w.i16(0);
    const auto* cls = findClass(suit::kClassId);
    DatagramReader r(data, w.size());
    assert(cls && client.handleCogInteriorEnter(71, r, requiredOther(*cls), cls->otherCount, false));
    assert(!r.remaining());
    room.handleEvent({EventType::CogInteriorUp, 71}, client, 0);
    wire.expect(71, suit::k_setAvatarJoined);
    float x, y, z, h;
    assert(!room.spawnPose(&x, &y, &z, &h));
    for (int n = 0; n < floors; ++n) {
        client.now_ += 10000;
        state("Elevator");
        state("Elevator");
        room.update(client, 0, 0, 0, client.now_);
        assert(room.floor_ == n && !room.seated() && !room.elevatorDoId_);
        assert(room.spawnPose(&x, &y, &z, &h) && !room.spawnPose(&x, &y, &z, &h));
        const int layout = !n ? 0 : n + 1 == floors ? 2 : 1;
        assert(strstr(room.assetBatch_.jobs_[0].path, ("floor_" + std::to_string(layout) + ".ttm").c_str()));
        if (baked) {
            assert(room.collision() && room.elevatorIn_.valid);
            assert(room.elevatorIn_.x == room.anchorTable_[layout][0].x);
            while (room.loadingAssets()) room.pumpAssets();
            assert(room.room_.loaded());
            render::Renderer renderer;
            lamps = room.elevatorFloorLights_;
            room.drawElevator(renderer, room.elevatorIn_, 1);
            checkLights(renderer, floors, n);
        }
        room.update(client, x, y, z, client.now_ + 6499);
        assert(!wire.sent);
        wire.blocked = true;
        room.update(client, x, y, z, client.now_ + 6500);
        wire.blocked = false;
        room.update(client, x, y, z, client.now_ + 6501);
        room.update(client, x, y, z, client.now_ + 6502);
        wire.expect(71, suit::k_elevatorDone);
        state("Battle");
        if (n + 1 == floors) break;
        state("Resting");
        auto& e = client.cogElevators_[0];
        e = {};
        e.active = true;
        e.doId = 80 + n;
        e.classId = dc::DistributedElevatorInt::kClassId;
        e.buildingDoId = 71;
        if (baked) {
            assert(room.elevatorOutPoint(&x, &y, &z, &h));
            strcpy(e.state, "opening");
            room.update(client, x, y, z, client.now_);
            assert(!wire.sent);
            strcpy(e.state, "waitEmpty");
            room.update(client, x, y, z, client.now_);
            wire.expect(e.doId, dc::DistributedElevator::k_requestBoard);
        }
        strcpy(e.state, "waitCountdown");
        e.stateStartMs = client.now_;
        e.slots[2] = client.avatarId();
        room.update(client, x, y, z, client.now_);
        assert(room.seated() && room.elevatorCountdown(client, client.now_ + 3000) == 87);
        // The server deletes this car without sending emptySlot.
        e.active = false;
    }
    // An extra ride after the top floor cannot select a sixth floor.
    state("Elevator");
    assert(client.cogInterior()->floor == floors - 1);
    state("Reward");
    room.update(client, 0, 0, 0, client.now_);
    u32 zone, building;
    assert(room.popVictory(&zone, &building) && zone == 2226 && building == 51);
    assert(!room.popVictory(&zone, &building));
    client.cogInterior_ = {};
    room.update(client, 0, 0, 0, client.now_);
    assert(!room.active() && !room.collision() && !room.loadingAssets() && !wire.sent);
}

// Keep one masked Loopy Lane chunk resident through the trip. A returned
// street must restore both the draw ranges and the original vertex indices.
static void maskBlock(CogBuildings& street, Model& chunk, std::vector<u16>& indices,
                      std::vector<u32>& counts) {
    for (int frame = 0; frame < 16 && !street.streetMaskRevision(); ++frame)
        street.pumpAssets(client);
    assert(street.streetMaskRevision() && street.blockOwned(client, 4));
    FILE* f = fopen("sdmc:/3ds/toontown3ds/data/zones/2200.tz", "rb");
    u32 header[16];
    assert(f && fread(header, sizeof(header), 1, f) && !memcmp(header, "TZ01", 4));
    const int stride = (header[1] & 0xffff) >= 2 ? 104 : 80;
    for (unsigned i = 0; i < header[3]; ++i) {
        u32 row[5];
        assert(!fseek(f, header[7] + i * stride, SEEK_SET) && fread(row, sizeof(row), 1, f));
        if (!row[4]) continue;
        ModelStaging job;
        assert(job.read(f, row[3], row[4], nullptr, true));
        job.numTextures_ = 0;
        while (job.pump(chunk, 10000) == ModelStaging::Result::Pending) {}
        if (chunk.numIndices_) {
            counts.clear();
            for (unsigned j = 0; j < chunk.numBatches(); ++j) counts.push_back(chunk.batch(j).numIndices);
            indices.assign(chunk.indices(), chunk.indices() + chunk.numIndices_);
            assert(CogBuildings::zoneDrawHook(&street, chunk, false));
            if (chunk.hideCount_) break;
        }
        chunk.unload();
    }
    fclose(f);
    assert(chunk.hideCount_);
}

static void returnToStreet(CogBuildings& street, Model& chunk, const std::vector<u16>& indices,
                           const std::vector<u32>& counts) {
    auto& b = client.cogBuildings_[0];
    b.active = true;
    b.numVictors = 1;
    b.victors[0] = client.avatarId();
    assert(!client.sendVictorReady(b.doId));
    for (const char* name : {"waitForVictors", "becomingToon", "toon"}) {
        u8 bytes[32];
        DatagramWriter w(bytes, sizeof(bytes));
        w.string(name);
        w.i16(0);
        DatagramReader r(bytes, w.size());
        assert(client.handleCogField(r, b.doId, dc::DistributedBuilding::k_setState));
        if (!strcmp(name, "waitForVictors")) {
            assert(client.sendVictorReady(b.doId));
            wire.expect(b.doId, dc::DistributedBuilding::k_setVictorReady);
        }
        if (!baked) continue;
        street.pumpAssets(client);
        assert(!street.streetMaskRevision() && !street.blockOwned(client, b.block));
        assert(CogBuildings::zoneDrawHook(&street, chunk, false));
        assert(!chunk.hideCount_ && std::equal(indices.begin(), indices.end(), chunk.indices()));
        for (unsigned i = 0; i < counts.size(); ++i) assert(chunk.batch(i).numIndices == counts[i]);
    }
}

int main() {
    baked = getenv("TT_DATA") != nullptr;
    client.transport_ = &wire;
    client.state_ = State::InZone;
    client.avatarId_ = 42;
    CogBuildings street;
    for (int floors : {1, 5}) {
        street.setZone(2200);
        street.setAnchor(4, 1, 2, 3, 0);
        auto& b = client.cogBuildings_[0];
        b = {};
        b.active = true;
        b.doId = 51;
        b.block = 4;
        b.track = 'c';
        b.numFloors = floors;
        b.state = CogBuildingState::Suit;
        b.interiorZoneId = floors == 1 ? 2704 : 0;
        auto& e = client.cogElevators_[0];
        e = {};
        e.active = true;
        e.doId = 61;
        e.classId = dc::DistributedElevatorExt::kClassId;
        e.buildingDoId = b.doId;
        float x, y, z, h;
        assert(street.suitElevatorPoint(client, &x, &y, &z, &h));
        strcpy(e.state, "opening");
        street.update(client, x, y, z, 0);
        assert(!wire.sent);
        strcpy(e.state, "waitEmpty");
        street.update(client, x, y, z, 1);
        wire.expect(61, dc::DistributedElevator::k_requestBoard);
        strcpy(e.state, "closing");
        e.slots[0] = 43;
        street.update(client, x, y, z, 2);
        assert(!street.popDestination());
        e.slots[1] = 42;
        street.update(client, x, y, z, 6000);
        assert(street.popDestination() == 2704);
        strcpy(e.state, "closed");
        street.update(client, x, y, z, 6001);
        assert(!street.popDestination() && !wire.sent);
        Model chunk;
        std::vector<u16> indices;
        std::vector<u32> counts;
        if (baked) maskBlock(street, chunk, indices, counts);
        for (int floor : {0, floors - 1, -1}) {
            const u8 data[] = {u8(floor)};
            DatagramReader r(data, sizeof(data));
            assert(client.handleCogField(r, e.doId, dc::DistributedElevatorExt::k_setFloor));
            assert(r.ok() && !r.remaining() && e.floor == floor);
            if (baked) {
                render::Renderer renderer;
                lamps = street.lights_;
                street.cabDecalFacing_[0] = {};
                street.drawSuit(renderer, client, 0, 7001);
                checkLights(renderer, floors, floor);
            }
        }
        e.active = false;
        b.active = false;
        ride(floors);
        returnToStreet(street, chunk, indices, counts);
    }
    // No polling between the two rides. Decoding must retain both entries.
    client.cogInterior_.active = true;
    client.cogInterior_.doId = 71;
    client.cogInterior_.numFloors = 3;
    state("Elevator");
    state("Battle");
    state("Resting");
    state("Elevator");
    assert(client.cogInterior()->floor == 1);
    street.unloadExterior();
    puts(baked ? "Baked cab lamps, floors and street mask restore passed"
               : "Cog building return and repeat ride passed");
}
