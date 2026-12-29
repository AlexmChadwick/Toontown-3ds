// Host replay of the production floor and ride camera. Use the same
// headers and dead stripping as hidden_replay.sh.
#include <citro3d.h>
#include <citro2d.h>
#include <cassert>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <memory>

C3D_FVec FVec3_New(float x, float y, float z) { return {x, y, z, 0}; }
void C3D_FrameSync() { assert(false && "no models published"); }
#define KEY_B (1u << 1)
#define private public
#include "world/cog_interior.h"
#include "world/remote_toons.h"
#undef private
#include "model_host.h"
#include "world/cog_interior.cpp"

namespace tt::world {
LoadStatus AssetLoader::poll(LoadTicket) { std::abort(); }
void AssetLoader::cancel(LoadTicket) { assert(false && "no worker"); }
CollisionWorld::~CollisionWorld() {}
void CollisionWorld::unload() {}
bool CollisionWorld::load(const char*) { return false; }
}

int main() {
    tt::world::CogInterior room;
    tt::net::CogInterior server;
    static tt::world::RemoteToons remotes;
    auto& peer = remotes.toons_[0];
    peer.active = true;
    peer.doId = 31;
    remotes.count_ = 1;
    server.doId = 100;
    server.numFloors = 4;
    server.numToons = 4;
    server.toons[1] = 27;
    server.toons[3] = peer.doId;
    room.metadataLoaded_ = true;
    for (int i = 0; i < 3; ++i) {
        room.anchorTable_[i][0] = {float(10 * i), 2, 3, 90, true};
        room.anchorTable_[i][1] = {-100, 0, 0, 0, true};
    }
    auto state = [&](const char* name) {
        strcpy(server.state, name);
        server.stateStartMs += 100;
        room.syncFloor(&server, 27);
        remotes.clearBattlePoses();
        room.placeRiders(server, 27, remotes);
    };
    float x, y, z, h;
    C3D_FVec eye, target;
    state("WaitForAllToonsInside");
    assert(!room.spawnPose(&x, &y, &z, &h) && room.floor_ == -1 && !peer.battlePosed);
    auto near = [](float a, float b) { return std::fabs(a - b) < .0001f; };
    for (int i = 0; i < 4; ++i) {
        room.elevatorSeat_ = 0;
        state("Elevator");
        const float anchor = i == 0 ? 0 : i == 3 ? 20 : 10;
        assert(room.floor_ == i && room.elevatorSeat_ == -1 && room.seated());
        assert(room.elevatorSeatPose(&x, &y, &z, &h));
        assert(near(x, anchor - 5) && near(y, 3.5f) && near(z, 3.1f) && h == 270);
        assert(peer.battlePosed && peer.battleAnim == tt::world::kAnimNeutral && !peer.battleOnce);
        assert(near(peer.x, anchor - 3) && near(peer.y, 4.5f) && near(peer.z, 3.1f) && peer.h == 270);
        assert(!room.spawnPose(&x, &y, &z, &h));
        room.syncFloor(&server, 27);
        assert(room.floor_ == i);
        const auto start = server.stateStartMs;
        assert(room.rideCamera(&eye, &target, start + 1000));
        assert(near(eye.x, anchor - 14) && near(eye.y, 2) && near(eye.z, 6.8f));
        assert(near(target.x, anchor) && near(target.y, 2) && near(target.z, eye.z));
        state("Battle");
        assert(!peer.battlePosed);
        assert(!room.rideCamera(&eye, &target, start + 7000));
        assert(!room.seated() && !room.spawnPose(&x, &y, &z, &h));
        state("Resting");
    }
    state("Elevator");
    room.shutdown();
    assert(!room.seated() && !room.active() && !room.elevatorOut_.valid);
    server.doId++;
    server.numToons = 0;
    state("Elevator");
    assert(room.floor_ == 0 && room.spawnPose(&x, &y, &z, &h));
    assert(near(x, -2) && near(y, 2) && near(z, 3));
    assert(!room.spawnPose(&x, &y, &z, &h));
    room.shutdown();
    puts("PASS four Cog floors, sparse rider slots, rotated ride, battle release and re-entry");
}
