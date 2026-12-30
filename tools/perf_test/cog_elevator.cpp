// Replay the stock building AI's field order through the production readers.
#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>

#define private public
#include "net/client.h"
#undef private
#include "world/elevator_pose.h"

using namespace tt::net;
namespace interior = tt::dc::DistributedSuitInterior;
using Door = CogInterior::ReserveDoor;

// Live updates, through the same entry point as a network message.
static bool send(Client& client, uint32_t doId, uint16_t field, const DatagramWriter& w, unsigned length) {
    client.evTail_ = client.evHead_; // the queue drops events once it is full
    const auto head = client.evHead_;
    DatagramReader r(w.data(), length);
    assert(client.handleCogField(r, doId, field));
    return client.evHead_ != head;
}

static void rejectedMessages(Client& client) {
    uint8_t bytes[256];
    DatagramWriter w(bytes, sizeof(bytes));
    auto ids = [&](std::initializer_list<uint32_t> list) {
        w.reset();
        w.u16(list.size() * 4);
        for (auto id : list) w.u32(id);
    };
    auto& room = client.cogInterior_;
    room = {};
    room.active = true;
    room.doId = 900;
    ids({0, 27, 0, 31});
    w.u16(0);
    assert(send(client, 900, interior::k_setToons, w, w.size()));
    const uint32_t seats[8] = {0, 27, 0, 31};
    auto kept = [&] { return room.numToons == 4 && !memcmp(room.toons, seats, sizeof(seats)); };
    assert(kept());
    ids({41, 42});
    w.u16(0);
    // Every cut, including a complete list without its last field.
    for (unsigned length = 0; length < w.size(); ++length)
        assert(!send(client, 900, interior::k_setToons, w, length) && kept());
    w.reset(); // one whole ID and half of another
    w.u16(6);
    w.u32(41);
    w.u16(42);
    w.u16(0);
    assert(!send(client, 900, interior::k_setToons, w, w.size()) && kept());
    ids({41, 42});
    w.u16(0);
    assert(send(client, 900, interior::k_setToons, w, w.size()));
    assert(room.numToons == 2 && room.toons[0] == 41 && room.toons[1] == 42 && !room.toons[3]);
    room = {};

    // The sibling readers that frames also sample.
    auto& building = client.cogBuildings_[0];
    building = {};
    building.active = true;
    building.doId = 901;
    building.numVictors = 1;
    building.victors[0] = 44;
    building.block = 7;
    ids({51, 52});
    for (unsigned length = 0; length < w.size(); ++length) {
        assert(!send(client, 901, tt::dc::DistributedBuilding::k_setVictorList, w, length));
        assert(building.numVictors == 1 && building.victors[0] == 44);
    }
    w.reset();
    w.u16(9);
    w.u32(2500);
    assert(!send(client, 901, tt::dc::DistributedBuilding::k_setBlock, w, 4) && building.block == 7);
    building = {};
    auto& cab = client.cogElevators_[0];
    cab = {};
    cab.active = true;
    cab.doId = 902;
    strcpy(cab.state, "waitEmpty");
    w.reset();
    w.string("closed");
    w.i16(0);
    assert(!send(client, 902, tt::dc::DistributedElevator::k_setState, w, w.size() - 1));
    assert(!strcmp(cab.state, "waitEmpty"));
    cab = {};
}

// The same tick read in different frames is a tie, in either order.
static void blockOwners(Client& client) {
    uint8_t bytes[64];
    DatagramWriter w(bytes, sizeof(bytes));
    auto& low = client.cogBuildings_[0];
    auto& high = client.cogBuildings_[1];
    auto arrive = [&](CogBuilding& b, int16_t tick, uint32_t now) {
        client.now_ = now;
        w.reset();
        w.string("suit");
        w.i16(tick);
        assert(send(client, b.doId, tt::dc::DistributedBuilding::k_setState, w, w.size()));
    };
    auto fresh = [&](bool swapped) {
        low = high = {};
        low.active = high.active = true;
        low.block = high.block = 7;
        low.doId = swapped ? 903 : 902;
        high.doId = swapped ? 902 : 903;
        assert(!client.cogBuildingOwner(7)); // no state yet
    };
    const int64_t delta = client.clockDeltaMs_;
    for (bool synced : {true, false}) for (bool swapped : {false, true}) {
        client.timeSynced_ = synced;
        client.clockDeltaMs_ = 0;
        auto owner = [&] { return client.cogBuildingOwner(7)->doId; };
        for (int gap : {0, 3, 7, 33, 500}) {
            fresh(swapped);
            arrive(low, 100, 1000);
            arrive(high, 100, 1000 + gap);
            assert(owner() == 903);
            fresh(swapped);
            arrive(high, 100, 1000);
            arrive(low, 100, 1000 + gap);
            assert(owner() == 903);
        }
        // One tick apart, across the 16-bit wrap, late packet first and last.
        for (int16_t tick : {int16_t(100), int16_t(32767), int16_t(-1)}) {
            const uint32_t now = uint32_t(uint16_t(tick)) * 10 + 50;
            for (bool late : {false, true}) {
                fresh(false);
                auto newer = [&] { arrive(low, int16_t(uint16_t(tick + 1)), now + (late ? 0 : 33)); };
                if (late) newer();
                arrive(high, tick, now + (late ? 33 : 0));
                if (!late) newer();
                assert(owner() == 902);
            }
        }
    }
    // States more than half a wrap apart keep their order once synced.
    client.timeSynced_ = true;
    client.clockDeltaMs_ = 0;
    fresh(false);
    arrive(high, 100, 1000);
    arrive(low, int16_t(uint16_t(40100)), 401000);
    assert(client.cogBuildingOwner(7)->doId == 902);
    // The first is also right when both are generated at the later time.
    arrive(high, 100, 401000);
    assert(client.cogBuildingOwner(7)->doId == 902);

    // Ticks read before the clock are widened when it arrives.
    client.timeSynced_ = false;
    fresh(false);
    arrive(high, 100, 5000);
    assert(!high.tickSynced);
    client.timeManagerId_ = 77;
    client.timeContext_ = 1;
    client.timeRequestMs_ = client.now_ = 5000;
    w.reset();
    w.u8(1);
    w.i32(200);
    w.u32(0);
    DatagramReader clock(bytes, w.size());
    client.handleSetField(clock, 77, tt::dc::TimeManager::k_serverTime);
    assert(client.timeSynced_ && high.tickSynced && high.stateTick == 100);
    client.timeManagerId_ = 0;
    client.clockDeltaMs_ = delta;
    client.timeSynced_ = false;
    low = high = {};
}

// setVictorList and setState are both optional fields of a generate.
static void victoryOrder(Client& client) {
    namespace bldg = tt::dc::DistributedBuilding;
    uint8_t bytes[128];
    DatagramWriter w(bytes, sizeof(bytes));
    auto generate = [&](bool stateFirst, const char* state, int16_t tick) {
        w.reset();
        w.u16(2);
        for (int i = 0; i < 2; ++i) {
            if ((i == 0) == stateFirst) {
                w.u16(bldg::k_setState);
                w.string(state);
                w.i16(tick);
            } else {
                w.u16(bldg::k_setVictorList);
                w.u16(8);
                w.u32(0);
                w.u32(45);
            }
        }
        DatagramReader r(bytes, w.size());
        assert(client.handleCogBuildingEnter(904, r, nullptr, 0, true));
        return client.findCogBuilding(904)->victoryRun;
    };
    auto& victor = client.toons_[0];
    const uint32_t me = client.avatarId_;
    for (bool stateFirst : {true, false}) for (auto state : {"becomingToon", "becomingToonFromCogdo"}) {
        client.clearCogObjects();
        client.avatarId_ = 45; // the local victor
        victor = {};
        assert(generate(stateFirst, state, 10));
        client.clearCogObjects();
        client.avatarId_ = 44;
        assert(!generate(stateFirst, state, 10));
        // A victor who appears later cannot lengthen the exit already running.
        victor.active = true;
        victor.doId = 45;
        assert(!generate(stateFirst, state, 10));
        assert(generate(stateFirst, state, 20)); // a new exit
        victor = {}; // nor can one who leaves shorten it
        assert(generate(stateFirst, state, 20) && client.findCogBuilding(904)->victoryRun);
        assert(!generate(stateFirst, "suit", 30));
    }
    client.clearCogObjects();
    client.avatarId_ = me;
}

int main() {
    static Client client;
    uint8_t bytes[256];
    DatagramWriter w(bytes, sizeof(bytes));
    CogElevator ext;
    ext.classId = tt::dc::DistributedElevatorExt::kClassId;
    assert(ext.floor == -1);
    for (int floor : {0, 1, 4, -1}) {
        w.reset();
        w.i8(floor);
        DatagramReader r(bytes, w.size());
        assert(client.applyCogElevatorField(ext, r, tt::dc::DistributedElevatorExt::k_setFloor));
        assert(!r.remaining() && ext.floor == floor);
        for (int j = 0; j < 5; ++j)
            assert(tt::world::floorLight(j, ext.floor, 5) == (j == floor ? 1 : .5f));
    }

    CogBuilding building;
    client.avatarId_ = 44;
    auto exterior = [&](const char* state) {
        w.reset();
        w.string(state);
        w.i16(0);
        DatagramReader r(bytes, w.size());
        assert(client.applyCogBuildingField(building, r, tt::dc::DistributedBuilding::k_setState));
        client.snapshotVictoryRun(building);
    };
    exterior("becomingCogdo");
    assert(building.state == CogBuildingState::Cogdo && building.cogdoDrop);
    for (auto name : {"cogdo", "waitForVictorsFromCogdo", "becomingCogdoFromCogdo"}) {
        exterior(name);
        assert(building.state == CogBuildingState::Cogdo && !building.cogdoDrop);
        assert(building.cogdoVictory == !strcmp(name, "waitForVictorsFromCogdo"));
    }
    exterior("waitForVictors");
    assert(building.suitVictory && !building.victoryRun);
    building.numVictors = 1;
    building.victors[0] = 45;
    exterior("becomingToon");
    assert(!building.suitVictory && !building.victoryRun);
    client.toons_[0].active = true;
    client.toons_[0].doId = 45;
    exterior("becomingToonFromCogdo");
    assert(building.state == CogBuildingState::BecomingToonFromCogdo && building.victoryRun);
    building.victors[0] = 44;
    exterior("becomingToon");
    assert(building.state == CogBuildingState::BecomingToon && building.victoryRun);

    CogInterior room;
    auto apply = [&](uint16_t field) {
        DatagramReader r(bytes, w.size());
        assert(w.ok() && client.applyCogInteriorField(room, r, field) && !r.remaining());
    };
    auto state = [&](const char* name) {
        w.reset();
        w.string(name);
        w.i16(0);
        apply(interior::k_setState);
    };
    auto roster = [&](std::initializer_list<uint32_t> active, std::initializer_list<uint32_t> reserves) {
        w.reset();
        for (auto ids : {active, reserves}) {
            w.u16(ids.size() * 4);
            for (auto id : ids) w.u32(id);
        }
        w.u16(reserves.size() * 2);
        for (size_t i = 0; i < reserves.size(); ++i) w.u16(25 + i);
        apply(interior::k_setSuits);
        assert(room.numSuits == active.size() && room.numReserves == reserves.size());
        int n = 0;
        for (auto id : active) assert(room.suits[n++] == id);
        n = 0;
        for (auto id : reserves) assert(room.reserveSuits[n++] == id);
    };

    roster({10, 11}, {});
    roster({10, 11}, {12});
    state("Elevator");
    state("Battle");
    roster({11, 10}, {12});
    assert(room.reserveDoor == Door::Idle);
    // No corresponding setState("ReservesJoining") on this AI.
    client.now_ = UINT32_MAX - 500;
    roster({11, 12}, {});
    const uint32_t start = client.now_;
    assert(room.reserveDoor == Door::Opening && room.reserveDoorMs == start);
    client.now_ += 1000;
    roster({11, 12}, {});
    assert(room.reserveDoorMs == start && !strcmp(room.state, "Battle"));
    assert(tt::world::reserveDoorOpen(false, start, client.now_) == .6875f);
    assert(tt::world::reserveDoorOpen(false, start, start + 3000) == 1);
    client.now_ += 2000;
    state("Battle");
    assert(room.reserveDoor == Door::Closing && room.reserveDoorMs == client.now_);
    const uint32_t close = client.now_;
    client.now_ += 100;
    state("Battle");
    assert(room.reserveDoorMs == close);
    assert(tt::world::reserveDoorOpen(true, close, close + 2000) == 1);
    assert(tt::world::reserveDoorOpen(true, close, close + 3000) == .3125f);
    assert(tt::world::reserveDoorOpen(true, close, close + 4000) == 0);
    state("Resting");
    assert(room.reserveDoor == Door::Idle);
    roster({11}, {13, 14});
    // No truncated roster may change the active list or open a door.
    for (unsigned length = 0; length < w.size(); ++length) {
        CogInterior snapshot = room;
        snapshot.numSuits = 0;
        DatagramReader r(bytes, length);
        assert(!client.applyCogInteriorField(snapshot, r, interior::k_setSuits));
        assert(snapshot.numSuits == 0 && snapshot.reserveDoor == Door::Idle);
    }
    w.reset();
    w.u16(0);
    w.u16(4);
    w.u32(12);
    w.u16(0);
    DatagramReader bad(bytes, w.size());
    assert(!client.applyCogInteriorField(room, bad, interior::k_setSuits));
    assert(room.numSuits == 1 && room.numReserves == 2);
    rejectedMessages(client);
    blockOwners(client);
    victoryOrder(client);
    printf("Cog elevator panel, roster and reserve doors passed. Elevator %zu, interior %zu bytes\n",
           sizeof(ext), sizeof(room));
}
