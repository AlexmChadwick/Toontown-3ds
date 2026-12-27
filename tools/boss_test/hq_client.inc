// Included by client_test.cpp. Replay stock elevator messages through Client's
// normal dispatcher, including the seat clear before the game gets a frame.
namespace {
namespace Elevator = dc::DistributedElevator;
namespace BossLift = dc::DistributedBossElevator;
namespace FactoryLift = dc::DistributedFactoryElevatorExt;
namespace MintLift = dc::DistributedMintElevatorExt;
namespace StageLift = dc::DistributedLawOfficeElevatorExt;
namespace Kart = dc::DistributedCogKart;
constexpr uint32_t kLift = 80001;
constexpr uint32_t kFloor = 80002;
constexpr uint32_t kDestination = Client::kDynamicZonesBegin + 17;

struct Ride {
    uint32_t entrance;
    uint16_t cls, normal, forced;
    uint32_t parent;
};
constexpr Ride kRides[] = {
    {11200, FactoryLift::kClassId, FactoryLift::k_setFactoryInteriorZone, FactoryLift::k_setFactoryInteriorZoneForce, 1},
    {12000, MintLift::kClassId, MintLift::k_setMintInteriorZone, MintLift::k_setMintInteriorZoneForce, 1},
    {13200, StageLift::kClassId, StageLift::k_setLawOfficeInteriorZone, StageLift::k_setLawOfficeInteriorZoneForce, 1},
    {10000, Kart::kClassId, Kart::k_setCountryClubInteriorZone, Kart::k_setCountryClubInteriorZoneForce, 1},
    {11100, dc::DistributedVPElevator::kClassId, BossLift::k_setBossOfficeZone, BossLift::k_setBossOfficeZoneForce, 1},
    {12100, dc::DistributedCFOElevator::kClassId, BossLift::k_setBossOfficeZone, BossLift::k_setBossOfficeZoneForce, 1},
    {13100, dc::DistributedCJElevator::kClassId, BossLift::k_setBossOfficeZone, BossLift::k_setBossOfficeZoneForce, kParentRender},
    {10100, dc::DistributedBBElevator::kClassId, BossLift::k_setBossOfficeZone, BossLift::k_setBossOfficeZoneForce, kParentRender},
};

template<typename Payload>
void receive(Client& c, uint16_t type, uint32_t object, Payload payload, bool invalid = false, int trim = 0) {
    uint8_t bytes[1056];
    DatagramWriter w(bytes, sizeof(bytes));
    w.u16(type);
    w.u32(object);
    payload(w);
    assert(w.ok());
    DatagramReader r(bytes, w.size() - trim);
    c.handleMessage(r);
    assert(r.ok() != invalid && !r.remaining());
}

void liftGenerate(Client& c, const Ride& ride, uint32_t id = kLift) {
    receive(c, msg::CLIENT_ENTER_OBJECT_REQUIRED_OTHER, id, [&](DatagramWriter& w) {
        w.u32(c.shardId_);
        w.u32(c.zoneId());
        w.u16(ride.cls);
        w.u32(70001); // building
        w.u32(31); // trip
        w.u8(0);
        w.u8(10);
        if (ride.cls == FactoryLift::kClassId || ride.cls == StageLift::kClassId) w.u8(0);
        if (ride.cls == MintLift::kClassId) w.u16(12500);
        if (ride.cls == Kart::kClassId) {
            w.u16(10500);
            for (int i = 1; i <= 6; ++i) w.i16(i * 10);
        }
        w.u16(1);
        w.u16(Elevator::k_setState);
        w.string("waitEmpty");
        w.i16(0);
    });
}

void field32(Client& c, uint32_t id, uint16_t field, uint32_t value, bool truncate = false) {
    receive(c, msg::CLIENT_OBJECT_SET_FIELD, id, [&](DatagramWriter& w) {
        w.u16(field);
        w.u32(value);
    }, truncate, truncate ? 1 : 0);
}

void finishRide(Client& c, RecordingTransport& transport, uint32_t parent) {
    const unsigned before = transport.messages;
    transport.parent = 0;
    assert(c.rideCogHqElevator());
    assert(transport.parent == parent && transport.messages == before + (parent ? 3 : 2));
    assert(!c.rideCogHqElevator() && !c.findCogElevator(kLift));
    assert(c.state_ == State::ChangingZone && c.targetZone_ == kDestination);
    assert(transport.location == 1);
    c.handleInterestDone(c.quietCtx_, 3);
    assert(!c.inZone() && transport.location == kDestination);
    c.handleInterestDone(c.zoneCtx_, 3);
    assert(c.inZone() && c.zoneId() == kDestination && !c.rideCogHqElevator());
}

void testHqRides(Client& c, RecordingTransport& transport) {
    for (const Ride& ride : kRides) {
        for (int forced = 0; forced < 2; ++forced) {
            c.cfg_.zoneId = ride.entrance;
            liftGenerate(c, ride);
            const CogElevator* lift = c.findCogElevator(kLift);
            assert(lift && lift->tripId == 31 && lift->minLaff == 10);
            if (ride.cls == FactoryLift::kClassId || ride.cls == StageLift::kClassId) assert(lift->origin == 0);
            if (ride.cls == MintLift::kClassId) assert(lift->origin == 1);
            if (ride.cls == Kart::kClassId) assert(lift->hasPose && lift->x == 1 && lift->h == 4);
            assert(!c.rideCogHqElevator());
            if (!forced) {
                assert(c.sendCogElevatorBoard(kLift));
                assert(transport.update(kLift, Elevator::k_requestBoard).remaining() == 0);
                receive(c, msg::CLIENT_OBJECT_SET_FIELD, kLift, [](DatagramWriter& w) {
                    w.u16(Elevator::k_fillSlot0);
                    w.u32(42);
                    w.u8(0);
                });
                assert(!c.sendCogElevatorBoard(kLift) && !c.rideCogHqElevator());
                receive(c, msg::CLIENT_OBJECT_SET_FIELD, kLift, [](DatagramWriter& w) {
                    w.u16(Elevator::k_setState);
                    w.string("waitCountdown");
                    w.i16(1);
                });
                assert(c.sendCogElevatorExit(kLift));
                assert(!transport.update(kLift, Elevator::k_requestExit).remaining());
                receive(c, msg::CLIENT_OBJECT_SET_FIELD, kLift, [](DatagramWriter& w) {
                    w.u16(Elevator::k_emptySlot0);
                    w.u32(42);
                    w.i8(0);
                    w.i16(0);
                    w.i16(1);
                }, true, 1);
                assert(lift->slots[0] == 42);
            }
            // Reject wrong classes, static zones, bad lengths and unallocated IDs.
            field32(c, kLift, ride.cls == Kart::kClassId ? MintLift::k_setMintInteriorZone : Kart::k_setCountryClubInteriorZone, kDestination);
            field32(c, kLift, ride.normal, 2000);
            field32(c, kLift, ride.normal, UINT32_MAX);
            field32(c, kLift, ride.normal, kDestination, true);
            assert(!c.rideCogHqElevator());
            field32(c, kLift, forced ? ride.forced : ride.normal, kDestination);
            if (!forced) {
                receive(c, msg::CLIENT_OBJECT_SET_FIELD, kLift, [](DatagramWriter& w) {
                    w.u16(Elevator::k_fillSlot0); // DistributedElevatorAI.clearFullNow
                    w.u32(0);
                    w.u8(0);
                });
            }
            assert(!lift->slots[0] && !c.sendCogElevatorBoard(kLift));
            field32(c, kLift, ride.normal, kDestination + 1);
            finishRide(c, transport, ride.parent);
        }
    }

    const Ride& factory = kRides[0];
    c.cfg_.zoneId = 2000;
    liftGenerate(c, factory);
    field32(c, kLift, factory.normal, kDestination);
    assert(!c.rideCogHqElevator() && !c.sendCogElevatorBoard(kLift));
    c.cfg_.zoneId = factory.entrance;
    receive(c, msg::CLIENT_OBJECT_SET_FIELD, kLift, [](DatagramWriter& w) {
        w.u16(Elevator::k_setState);
        w.string("closing");
        w.i16(0);
    });
    assert(!c.sendCogElevatorBoard(kLift));
    for (int i = 1; i <= kMaxCogElevators; ++i) liftGenerate(c, factory, kLift + i);
    assert(c.findCogElevator(kLift) && !c.findCogElevator(kLift + kMaxCogElevators));
    field32(c, kLift, factory.normal, kDestination);
    c.forceReconnect("pending HQ ride");
    c.state_ = State::InZone;
    c.avatarId_ = 42;
    assert(!c.rideCogHqElevator() && !c.findCogElevator(kLift));
    std::puts("HQ elevators: normal and forced rides, same-update seat clears, caps and reset: PASS");
}

void testFactory(Client& c, RecordingTransport& transport) {
    namespace Level = dc::DistributedLevel;
    namespace Factory = dc::DistributedFactory;
    c.cfg_.zoneId = kDestination;
    receive(c, msg::CLIENT_ENTER_OBJECT_REQUIRED, kFloor, [&](DatagramWriter& w) {
        w.u32(c.shardId_);
        w.u32(kDestination);
        w.u16(Factory::kClassId);
        w.u32(kDestination);
        w.u16(8);
        w.u32(99);
        w.u32(c.avatarId());
        w.u8(1);
        w.u16(11500);
    });
    const LevelObj* factory = c.levelObj(kFloor);
    assert(factory && !factory->isRoom() && factory->levelId == 11500 && factory->entranceId == 1);
    assert(factory->numPlayers == 2 && factory->playerIds[1] == c.avatarId());
    receive(c, msg::CLIENT_OBJECT_SET_FIELD, kFloor, [](DatagramWriter& w) {
        w.u16(Level::k_setPlayerIds);
        w.u16(20);
        for (int i = 0; i < 5; ++i) w.u32(i);
    }, true);
    assert(factory->numPlayers == 2 && factory->playerIds[0] == 99);
    constexpr int count = Client::kMaxLevelVisZones;
    uint32_t ids[count + 1];
    for (int i = 0; i <= count; ++i) ids[i] = kDestination + i + 1;
    auto zoneList = [&](int size, bool invalid) {
        receive(c, msg::CLIENT_OBJECT_SET_FIELD, kFloor, [&](DatagramWriter& w) {
            w.u16(Level::k_setZoneIds);
            w.u16(4 * size);
            for (int i = 0; i < size; ++i) w.u32(ids[i]);
        }, invalid);
    };
    zoneList(kMaxLevelZones, false);
    zoneList(kMaxLevelZones + 1, true);
    assert(factory->numZones == kMaxLevelZones && factory->zoneIds[kMaxLevelZones - 1] == ids[kMaxLevelZones - 1]);
    assert(c.setLevelVisibility(kDestination, ids, count));
    DatagramReader interest(transport.bytes, transport.size);
    assert(interest.u16() == msg::CLIENT_ADD_INTEREST_MULTIPLE);
    interest.u32();
    assert(interest.u16() == 3 && interest.u32() == c.shardId_);
    assert(interest.u16() == count + 1 && interest.u32() == kDestination);
    for (int i = 0; i < count; ++i) assert(interest.u32() == ids[i]);
    assert(interest.ok() && !interest.remaining());
    const unsigned before = transport.messages;
    assert(!c.setLevelVisibility(kDestination, ids, count + 1));
    assert(!c.setLevelVisibility(kDestination - 1, ids, count));
    assert(!c.setLevelVisibility(kDestination, nullptr, 1));
    ids[count - 1] = 0;
    assert(!c.setLevelVisibility(kDestination, ids, count));
    assert(transport.messages == before && c.zoneId() == kDestination);
    receive(c, msg::CLIENT_OBJECT_SET_FIELD, kFloor, [](DatagramWriter& w) { w.u16(Factory::k_setDefeated); });
    assert(factory->defeated);
    receive(c, msg::CLIENT_OBJECT_LEAVING, kFloor, [](DatagramWriter&) {});
    assert(!c.levelObj(kFloor));
    std::puts("Factory: player order, complete visibility, defeat and removal: PASS");
}

void testFloors(Client& c, RecordingTransport& transport) {
    namespace Stage = dc::DistributedStage;
    namespace Club = dc::DistributedCountryClub;
    for (int club = 0; club < 2; ++club) {
        c.cfg_.zoneId = kDestination - 1;
        receive(c, msg::CLIENT_ENTER_OBJECT_REQUIRED, kFloor, [&](DatagramWriter& w) {
            w.u32(c.shardId_);
            w.u32(c.zoneId());
            w.u16(club ? Club::kClassId : Stage::kClassId);
            w.u32(c.zoneId());
            if (club) w.u16(0); // setBlockedRooms
            w.u16(club ? 10500 : 13300);
            w.u16(1);
            w.u8(0);
        });
        assert(c.facility() && c.facility()->zoneId == c.zoneId());
        namespace E = dc::DistributedElevatorFSM;
        namespace F = dc::DistributedElevatorFloor;
        namespace B = dc::DistributedClubElevator;
        receive(c, msg::CLIENT_ENTER_OBJECT_REQUIRED_OTHER, kLift, [&](DatagramWriter& w) {
            w.u32(c.shardId_);
            w.u32(c.zoneId());
            w.u16(club ? B::kClassId : F::kClassId);
            w.u32(kFloor);
            w.u32(3);
            w.u8(0);
            w.u8(0);
            w.u16(1); // locked
            w.u16(0);
            w.u32(991); // latch
            w.u16(1);
            w.u16(E::k_setState);
            w.string("WaitEmpty");
            w.i16(0);
        });
        assert(!c.sendLevelElevatorBoard(kLift));
        receive(c, msg::CLIENT_OBJECT_SET_FIELD, kLift, [&](DatagramWriter& w) {
            w.u16(club ? B::k_setLocked : F::k_setLocked);
            w.u16(0);
        });
        assert(c.sendLevelElevatorBoard(kLift));
        assert(!transport.update(kLift, E::k_requestBoard).remaining());
        field32(c, kLift, E::k_fillSlot0, c.avatarId());
        assert(!c.sendLevelElevatorBoard(kLift));
        const uint16_t field = club ? Club::k_setCountryClubZone : Stage::k_setStageZone;
        field32(c, kFloor, club ? Stage::k_setStageZone : Club::k_setCountryClubZone, kDestination);
        field32(c, kFloor, field, c.zoneId());
        field32(c, kFloor, field, kDestination, true);
        assert(!c.rideCogHqElevator());
        field32(c, kFloor, field, kDestination);
        receive(c, msg::CLIENT_OBJECT_LEAVING, kFloor, [](DatagramWriter&) {});
        assert(!c.facility());
        finishRide(c, transport, 0);
    }
    std::puts("Stage and club: ride survives deletion of the old floor: PASS");
}
} // namespace

namespace {
void testBossZones(Client& c) {
    FILE* f = std::fopen("sdmc-out/boss-test/boss_enters.bin", "rb");
    assert(f);
    for (uint32_t lobby : {11100u, 12100u, 13100u, 10100u}) {
        uint8_t payload[1024];
        uint16_t cls = 0;
        uint32_t length = 0;
        assert(std::fread(&cls, sizeof(cls), 1, f) == 1);
        assert(std::fread(&length, sizeof(length), 1, f) == 1 && length <= sizeof(payload));
        assert(std::fread(payload, length, 1, f) == 1);
        c.state_ = State::InZone;
        c.shardId_ = 200000000;
        c.avatarId_ = 42;
        c.cfg_.zoneId = lobby;
        const auto generate = [&](uint32_t shard, uint32_t zone, int trim = 0) {
            receive(c, msg::CLIENT_ENTER_OBJECT_REQUIRED_OTHER, 80003, [&](DatagramWriter& w) {
                w.u32(shard);
                w.u32(zone);
                w.u16(cls);
                w.bytes(payload, length);
            }, trim != 0, trim);
        };
        generate(c.shardId_, lobby);
        assert(!c.boss());
        assert(c.changeZone(kDestination));
        c.handleInterestDone(c.quietCtx_, 3);
        generate(c.shardId_, kDestination + 1);
        generate(c.shardId_ + 1, kDestination);
        generate(c.shardId_, kDestination, 1);
        assert(!c.boss());
        generate(c.shardId_, kDestination);
        assert(c.boss() && !std::strcmp(c.boss()->phase, "WaitForToons"));
        assert(!c.sendBossEnter());
        c.handleInterestDone(c.zoneCtx_, 3);
        assert(c.inZone() && c.sendBossEnter());
        c.forceReconnect("boss office dropped");
        assert(!c.boss() && c.zoneId() == lobby && c.targetZone_ == lobby && !c.sendBossEnter());
    }
    assert(std::fgetc(f) == EOF);
    std::fclose(f);
    std::puts("Boss office generation, quiet-zone ordering and all four reconnect lobbies: PASS");
}
} // namespace
