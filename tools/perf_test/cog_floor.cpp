// DistributedSuitInteriorAI.exitResting deletes the elevator with the riders still aboard.
#include <cassert>
#include <cstring>
#define private public
#include "world/cog_interior.h"
#undef private

namespace tt::world {
LoadStatus AssetLoader::poll(LoadTicket) { return LoadStatus::Invalid; }
void AssetLoader::cancel(LoadTicket) { assert(false); }
}

static void climb(bool event) {
    using namespace tt;
    static net::Client client;
    client.avatarId_ = 123;
    auto& interior = client.cogInterior_;
    interior.active = true;
    interior.doId = 456;
    interior.numFloors = 2;
    world::CogInterior room;
    room.metadataLoaded_ = true;
    room.anchorTable_[0][1] = {10, 0, 0, 0, true};
    room.anchorTable_[2][0] = {20, 0, 0, 0, true};
    room.anchorTable_[2][1] = {30, 0, 0, 0, true};
    float x, y, z, h;
    auto state = [&](const char* name, uint32_t now) {
        strcpy(interior.state, name);
        interior.stateStartMs = now;
        if (event || now == 1)
            room.handleEvent({net::EventType::CogInteriorState, interior.doId}, client, now);
        room.update(client, 0, 0, 0, now);
    };
    state("Elevator", 1);
    assert(room.spawnPose(&x, &y, &z, &h));
    auto& car = client.cogElevators_[0];
    car.active = true;
    car.classId = dc::DistributedElevatorInt::kClassId;
    car.doId = 789;
    car.buildingDoId = interior.doId;
    car.slots[0] = client.avatarId();
    strcpy(car.state, "closing");
    state("Resting", 2);
    assert(room.seated() && room.elevatorSeatPose(&x, &y, &z, &h));
    assert(!room.spawnPose(&x, &y, &z, &h));

    car.active = false;
    state("Elevator", 3);
    assert(!room.seated() && !room.elevatorSeatPose(&x, &y, &z, &h));
    assert(room.spawnPose(&x, &y, &z, &h) && x == 20 && y == 2);
    state("Battle", 4);
    assert(!room.spawnPose(&x, &y, &z, &h));
    assert(!room.seated());
    room.shutdown();
}

int main() {
    climb(true);
    climb(false);
}
