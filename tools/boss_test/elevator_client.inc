#include <initializer_list>

// Real client dispatch, including inherited required fields and quiet-zone interests.
static void testHqElevators() {
    namespace E = dc::DistributedElevator;
    namespace F = dc::DistributedFactoryElevatorExt;
    namespace M = dc::DistributedMintElevatorExt;
    namespace L = dc::DistributedLawOfficeElevatorExt;
    namespace K = dc::DistributedCogKart;
    namespace B = dc::DistributedBossElevator;
    struct Ride {
        uint16_t cls, normal, forced;
        uint32_t origin, parent;
    };
    const Ride rides[] = {
        {F::kClassId, F::k_setFactoryInteriorZone, F::k_setFactoryInteriorZoneForce, 11200, kParentHidden},
        {M::kClassId, M::k_setMintInteriorZone, M::k_setMintInteriorZoneForce, 12000, kParentHidden},
        {L::kClassId, L::k_setLawOfficeInteriorZone, L::k_setLawOfficeInteriorZoneForce, 13200, kParentHidden},
        {K::kClassId, K::k_setCountryClubInteriorZone, K::k_setCountryClubInteriorZoneForce, 10000, kParentHidden},
        {dc::DistributedVPElevator::kClassId, B::k_setBossOfficeZone, B::k_setBossOfficeZoneForce, 11100, kParentHidden},
        {dc::DistributedCFOElevator::kClassId, B::k_setBossOfficeZone, B::k_setBossOfficeZoneForce, 12100, kParentHidden},
        {dc::DistributedCJElevator::kClassId, B::k_setBossOfficeZone, B::k_setBossOfficeZoneForce, 13100, kParentRender},
        {dc::DistributedBBElevator::kClassId, B::k_setBossOfficeZone, B::k_setBossOfficeZoneForce, 10100, kParentRender},
    };

    RecordingTransport transport;
    Client client;
    assert(client.start(transport, ClientConfig{}));
    client.avatarId_ = 42;
    client.shardId_ = 123;
    constexpr uint32_t destination = 61001;
    uint32_t elevator = 801;
    auto pump = [&] {
        client.update(client.now_ + 16);
        return client.rideCogHqElevator();
    };
    uint8_t buffer[128];
    DatagramWriter w(buffer, sizeof(buffer));
    auto deliver = [&](bool valid = true, uint32_t unread = 0) {
        assert(w.ok());
        DatagramReader r(w.data(), w.size());
        client.handleMessage(r);
        assert(r.ok() == valid && r.remaining() == unread);
        w.reset();
    };
    auto arrivals = [&] {
        unsigned count = 0;
        Event event;
        while (client.pollEvent(event))
            if (event.type == EventType::EnteredZone) ++count;
        assert(!client.droppedEvents());
        return count;
    };
    auto generate = [&](const Ride& ride, bool seated = false, bool trailing = false) {
        assert(arrivals() == 0);
        client.state_ = State::InZone;
        client.cfg_.zoneId = ride.origin;
        w.u16(seated ? msg::CLIENT_ENTER_OBJECT_REQUIRED_OTHER : msg::CLIENT_ENTER_OBJECT_REQUIRED);
        w.u32(elevator);
        w.u32(client.shardId_);
        w.u32(ride.origin);
        w.u16(ride.cls);
        w.u32(100); // building
        w.u32(1);   // trip
        w.u8(0);    // anti-shuffle
        w.u8(0);    // min laff
        if (ride.cls == F::kClassId || ride.cls == L::kClassId) w.u8(0);
        if (ride.cls == M::kClassId) w.u16(elevator == 801 ? 12500 : 12600);
        if (ride.cls == K::kClassId) {
            w.u16(10500);
            for (int i = 0; i < 6; ++i) w.i16(0);
        }
        if (seated) {
            w.u16(1);
            w.u16(E::k_fillSlot2);
            w.u32(42);
            w.u8(0);
        }
        if (trailing) w.u8(0x63);
        deliver(true, trailing ? 1 : 0);
        if (!trailing) assert(client.findCogElevator(elevator));
    };
    auto field = [&](uint16_t id) {
        w.u16(msg::CLIENT_OBJECT_SET_FIELD);
        w.u32(elevator);
        w.u16(id);
    };
    auto seat = [&](uint32_t rider) {
        field(E::k_fillSlot2);
        w.u32(rider);
        w.u8(0);
        deliver(true, client.findCogElevator(elevator) ? 0 : 5);
    };
    auto state = [&](const char* name) {
        field(E::k_setState);
        w.string(name);
        w.i16(0);
        deliver();
    };
    auto exitSeat = [&](uint32_t rider) {
        field(E::k_emptySlot2);
        w.u32(rider);
        w.u8(0);
        w.i16(0);
        w.i16(0);
        deliver();
    };
    auto interest = [&](uint32_t context, uint32_t zone) {
        DatagramReader r(transport.bytes, transport.size);
        assert(r.u16() == msg::CLIENT_ADD_INTEREST && r.u32() == context);
        const uint16_t handle = r.u16();
        assert(r.u32() == client.shardId_ && r.u32() == zone && r.ok() && !r.remaining());
        client.handleInterestDone(context, handle);
        assert(arrivals() == (zone == destination ? 1u : 0u));
    };

    auto assign = [&](const Ride& ride, uint32_t zone) {
        field(ride.normal);
        w.u32(zone);
        deliver();
    };

    // Both allocation orders, with the old Mint still visible when the new one closes.
    const Ride& mint = rides[1];
    generate(mint, true, true);
    assert(!client.findCogElevator(elevator));
    field(mint.normal);
    w.u32(destination);
    deliver(true, 4);
    assert(!client.hqRidePending());
    generate(mint, true);
    generate(mint, false, true);
    assert(client.findCogElevator(elevator)->slots[2] == 42);
    assign(mint, destination);
    assert(client.hqRidePending());
    client.clearCogObjects();

    for (uint32_t first : {801u, 802u}) {
        elevator = first;
        generate(mint);
        elevator = first == 801 ? 802 : 801;
        generate(mint);
        elevator = 801;
        assert(client.sendCogElevatorBoard(elevator));
        elevator = 802;
        assert(client.sendCogElevatorBoard(elevator));
        seat(42);
        seat(0);
        assert(!pump() && client.zoneId() == mint.origin);
        elevator = 801;
        assign(mint, destination + 1);
        assert(!pump() && client.zoneId() == mint.origin);
        elevator = 802;
        assign(mint, destination);
        assert(pump());
        interest(client.quietCtx_, 1);
        interest(client.zoneCtx_, destination);
        assert(client.inZone() && client.zoneId() == destination);
        assert(client.restoreHqParent(true));
    }
    // Either a successful request or the local seat in a generate can identify the ride.
    elevator = 801;
    for (bool seated : {false, true}) {
        generate(mint, seated);
        if (!seated) assert(client.sendCogElevatorBoard(elevator));
        seat(0);
        assert(!pump());
        assign(mint, destination);
        assert(pump());
        interest(client.quietCtx_, 1);
        interest(client.zoneCtx_, destination);
        assert(client.restoreHqParent(true));
    }
    generate(mint);
    transport.blocked = true;
    assert(!client.sendCogElevatorBoard(elevator));
    transport.blocked = false;
    assign(mint, destination);
    assert(!pump());
    assert(client.sendCogElevatorBoard(elevator));
    field(E::k_rejectBoard);
    w.u32(42);
    w.u8(4);
    deliver();
    assign(mint, destination);
    assert(!pump());
    // A confirmed exit releases the ride. A silently ignored request does not.
    seat(42);
    state("waitEmpty");
    assert(client.sendCogElevatorExit(elevator));
    exitSeat(42);
    assign(mint, destination);
    assert(!pump());
    client.clearCogObjects();
    const Ride& vp = rides[4];
    generate(vp, true);
    state("waitCountdown");
    assert(client.sendCogElevatorExit(elevator));
    assert(!transport.update(elevator, E::k_requestExit).remaining());
    state("closing");
    const unsigned beforeClose = transport.messages;
    assert(!client.sendCogElevatorExit(elevator) && transport.messages == beforeClose);
    assign(vp, destination);
    seat(0);
    assert(pump());
    interest(client.quietCtx_, 1);
    interest(client.zoneCtx_, destination);
    assert(client.restoreHqParent(true));

    generate(vp);
    seat(43);
    exitSeat(43);
    assert(!client.findCogElevator(elevator)->slots[2]);
    seat(42);
    client.update(client.now_ + 1000);
    exitSeat(0);
    assert(client.findCogElevator(elevator)->slots[2] == 42);
    exitSeat(43);
    assert(client.findCogElevator(elevator)->slots[2] == 42);
    seat(0);
    client.update(client.now_ + 5100);
    assert(!pump() && !client.sendCogElevatorBoard(elevator));
    assign(vp, destination);
    assert(pump());
    interest(client.quietCtx_, 1);
    interest(client.zoneCtx_, destination);
    assert(client.restoreHqParent(true));

    generate(mint);
    seat(42);
    generate(mint); // replacement object, same ID
    assign(mint, destination);
    assert(!pump());
    client.clearCogObjects();

    for (const Ride& ride : rides) {
        // Assignment first, late clear, forced travel, and clear first across or within one update.
        for (int mode = 0; mode < 5; ++mode) {
            generate(ride);
            seat(43);
            seat(0);
            field(E::k_rejectBoard);
            w.u32(42);
            w.u8(4);
            deliver();
            assert(!client.rideCogHqElevator());
            if (mode != 2) {
                assert(client.sendCogElevatorBoard(elevator));
                assert(!transport.update(elevator, E::k_requestBoard).remaining());
                seat(42);
            }
            assert(!client.rideCogHqElevator());
            if (mode >= 3) {
                field(E::k_setElevatorTripId); // exitWaitCountdown starts a new trip
                w.u32(2);
                deliver();
                seat(0);
                if (mode == 3) {
                    const unsigned sent = transport.messages;
                    client.update(client.now_ + 5100);
                    assert(!client.rideCogHqElevator() && client.zoneId() == ride.origin);
                    assert(!client.sendCogElevatorBoard(elevator)); // proximity timer expired
                    assert(transport.messages == sent);
                }
            }
            field(mode == 2 ? ride.forced : ride.normal);
            w.u32(destination);
            deliver();
            assert(!client.sendCogElevatorBoard(elevator));
            assert(!client.sendCogElevatorExit(elevator));
            if (mode == 0) {
                seat(0); // DistributedElevatorAI.clearFullNow
                assert(!client.findCogElevator(elevator)->slots[2]);
            } else if (mode == 2) {
                field(ride.normal);
                w.u32(destination + 1); // a pending destination cannot be replaced
                deliver();
            }
            transport.parent = 0;
            transport.blocked = true;
            assert(!client.rideCogHqElevator() && client.inZone());
            transport.blocked = false;
            assert(client.rideCogHqElevator());
            assert(transport.parent == ride.parent && client.state_ == State::ChangingZone);
            assert(!client.findCogElevator(elevator));
            if (mode == 1) seat(0); // late clear from the old interest
            assert(!client.rideCogHqElevator());
            interest(client.quietCtx_, 1);
            interest(client.zoneCtx_, destination);
            assert(client.inZone() && client.zoneId() == destination);
            assert(!client.rideCogHqElevator());
            if (ride.origin == 11100 || ride.origin == 12100) {
                client.boss_.active = true;
                client.boss_.doId = 900;
                assert(client.sendBossEnter()); // asset loading won the race
                assert(!transport.update(900, dc::DistributedBossCog::k_avatarEnter).remaining());
            }
            const unsigned before = transport.messages;
            if (ride.parent == kParentHidden) {
                assert(!client.restoreHqParent(false));
                assert(!client.sendPosHpr(1, 2, 3, 4, 0, 0) && !client.sendStop());
                transport.blocked = true;
                assert(!client.restoreHqParent(true));
                transport.blocked = false;
                assert(!client.sendPosHpr(1, 2, 3, 4, 0, 0));
                assert(transport.messages == before && transport.parent == kParentHidden);
            }
            assert(client.restoreHqParent(true) && client.restoreHqParent(true));
            assert(transport.parent == kParentRender);
            assert(transport.messages == before + (ride.parent == kParentHidden ? 1u : 0u));
            assert(client.sendPosHpr(1, 2, 3, 4, 0, 0));
            assert(transport.update(42, dc::DistributedSmoothNode::k_setSmPosHpr).i16() == 10);
        }
    }

    auto checkTravel = [&](const Ride& ride, uint32_t context, unsigned count) {
        assert(transport.messages == count && count <= 5);
        for (unsigned index = 0; index < count; ++index) {
            auto r = transport.sent(index);
            const uint32_t zone = index <= 2 ? 1 : destination;
            if (index == 0) {
                assert(r.u16() == msg::CLIENT_OBJECT_SET_FIELD && r.u32() == 42);
                assert(r.u16() == dc::DistributedNode::k_setParent && r.u32() == ride.parent);
            } else if (index % 2) {
                assert(r.u16() == msg::CLIENT_OBJECT_LOCATION && r.u32() == 42);
                assert(r.u32() == 123 && r.u32() == zone);
            } else {
                assert(r.u16() == msg::CLIENT_ADD_INTEREST && r.u32() == context + (index == 4));
                assert(r.u16() == 3 && r.u32() == 123 && r.u32() == zone);
            }
            assert(r.ok() && !r.remaining());
        }
    };
    for (const Ride& ride : rides) {
        for (unsigned stop = 0; stop < 5; ++stop) {
            generate(ride);
            assert(client.sendCogElevatorBoard(elevator));
            seat(42);
            seat(0);
            assert(!pump() && client.zoneId() == ride.origin);
            assign(ride, destination);
            const uint32_t ctx = client.nextContext_;
            transport.messages = 0;
            transport.record = true;
            transport.blockAt = stop;
            assert(pump() == (stop != 0));
            if (stop >= 3) interest(ctx, 1);
            checkTravel(ride, ctx, stop);
            if (!stop) {
                assert(client.inZone() && client.hqRidePending());
            } else {
                assert(client.changingZone() && client.targetZone_ == destination);
                assert(!client.zoneCtx_ && client.quietCtx_ == (stop < 3 ? 0 : ctx));
                assert(client.nextContext_ == ctx + (stop >= 3));
                client.handleInterestDone(0, 3);
                client.handleInterestDone(client.nextContext_, 3);
                assert(client.changingZone() && !pump());
                checkTravel(ride, ctx, stop);
            }
            assert(client.zoneId() == (stop == 4 ? destination : ride.origin));
            transport.blockAt = ~0u;
            assert(pump() == (stop == 0));
            if (stop < 3) interest(ctx, 1);
            checkTravel(ride, ctx, 5);
            client.handleInterestDone(ctx, 3); // duplicate quiet acknowledgement
            client.handleInterestDone(ctx + 1, 2); // wrong handle
            assert(client.changingZone() && !pump());
            interest(ctx + 1, destination);
            assert(client.inZone() && client.zoneId() == destination && !pump());
            checkTravel(ride, ctx, 5);
            transport.record = false;
            assert(client.restoreHqParent(true));
        }
    }

    // Lose the socket before assignment, while waiting for quiet, and after quiet.
    for (const Ride& ride : rides) {
        for (unsigned sends : {0u, 3u, 5u}) {
            generate(ride);
            assert(client.sendCogElevatorBoard(elevator));
            seat(42);
            seat(0);
            assert(!pump() && client.zoneId() == ride.origin);
            const uint32_t ctx = client.nextContext_;
            transport.messages = 0;
            transport.record = true;
            if (sends) {
                assign(ride, destination);
                assert(pump());
                if (sends == 5) interest(ctx, 1);
            }
            checkTravel(ride, ctx, sends);
            transport.connected = false;
            assert(!pump() && client.state_ == State::Backoff && client.zoneId() == ride.origin);
            assert(!client.hqRidePending() && !client.findCogElevator(elevator));
            checkTravel(ride, ctx, sends);
            transport.record = false;
            client.update(client.backoffUntil_);
            ++transport.sessionId;
            assert(!pump() && client.state_ == State::Hello);
            // Resume at owner arrival after login, with no elevator or boss generated.
            client.avatarId_ = 42;
            client.shardId_ = 123;
            client.setState(State::EnterZone);
            client.timeSynced_ = true;
            client.zoneReadyMs_ = client.now_;
            assert(!pump() && client.inZone() && client.zoneId() == ride.origin);
            assert(transport.parent == kParentRender);
            assert(arrivals() == 1);
            const unsigned rejoined = transport.messages;
            generate(ride);
            assign(ride, destination); // old ID, no new boarding
            assert(!pump() && client.zoneId() == ride.origin && transport.messages == rejoined);
            assert(!client.hqRidePending() && client.restoreHqParent(false));
            client.clearCogObjects();
        }
    }

    generate(rides[0]);
    seat(42);
    field(B::k_setBossOfficeZone); // mismatched class
    w.u32(destination);
    deliver();
    field(F::k_setFactoryInteriorZone);
    w.u16(23); // truncated zone
    deliver(false);
    field(F::k_setFactoryInteriorZone);
    w.u32(destination);
    w.u8(1); // a valid zone followed by an extra byte must not publish
    deliver(true, 1);
    assert(!client.hqRidePending());
    field(F::k_setFactoryInteriorZone);
    w.u32(2000); // static zone
    deliver();
    assert(!client.rideCogHqElevator());
    field(F::k_setFactoryInteriorZone);
    w.u32(destination);
    deliver();
    assert(client.hqRidePending());
    w.u16(msg::CLIENT_OBJECT_LEAVING);
    w.u32(elevator);
    deliver();
    assert(!client.rideCogHqElevator());
    assert(!client.hqRidePending());
    ++elevator;
    generate(rides[0]);
    assert(client.sendCogElevatorBoard(elevator));
    assert(!transport.update(elevator, E::k_requestBoard).remaining());
    client.stop();
    std::puts("HQ elevator destinations: eight classes, two IDs, clear orders, reboard, queue retries, render and reconnect: PASS");
}
