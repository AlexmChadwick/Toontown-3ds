// Exercise the gameplay client and actual wire format without a live server.
#include <cassert>
#include <cstdio>
#include <initializer_list>
#define private public
#include "net/client.h"
#undef private
#include "net/connection.h"
#include "net/msg_types.h"
#include "world/place_handoff.h"
#include "net/pose_broadcast.h"

using namespace tt::net;

struct Wire : Transport {
    void connect(const char*, uint16_t) override {}
    void disconnect() override {}
    Status status() const override { return Status::Connected; }
    uint32_t session() const override { return 1; }
    const char* lastError() const override { return ""; }
    int recvMessage(uint8_t*, uint32_t) override { return 0; }
    void setHeartbeat(bool) override {}

    uint8_t data[32][256];
    uint32_t sizes[32];
    int count = 0;
    bool reject = false;
    int rejectAt = -1;
    bool sendMessage(const uint8_t* msg, uint32_t size) override {
        if (reject || count == rejectAt) return false;
        assert(count < 32 && size <= sizeof(data[0]));
        memcpy(data[count], msg, size);
        sizes[count++] = size;
        return true;
    }
    DatagramReader read(int i, uint16_t type) const {
        assert(i >= 0 && i < count);
        DatagramReader r(data[i], sizes[i]);
        assert(r.u16() == type);
        return r;
    }
    DatagramReader field(int i, uint32_t id, uint16_t fieldId) const {
        auto r = read(i, msg::CLIENT_OBJECT_SET_FIELD);
        assert(r.u32() == id && r.u16() == fieldId && r.ok());
        return r;
    }
};

static void enter(Client& c, Wire& wire, uint32_t zone) {
    c.transport_ = &wire;
    c.resetWorld();
    c.cfg_ = {};
    c.cfg_.zoneId = c.lastStaticZone_ = zone;
    c.shardId_ = 321;
    c.avatarId_ = 123;
    c.state_ = State::InZone;
    c.session_ = wire.session();
    c.numVisZones_ = 0;
    c.now_ = 10000;
    wire.count = 0;
}

static void beforeQuiet(Client& c, Wire& wire) {
    tt::world::PlaceHandoff handoff;
    // A destroyed dynamic floor has already rejoined the static zone.
    // Suppress the old pose until the map is installed, then send one
    // stationary landing without a second quiet-zone transition.
    enter(c, wire, 2000);
    handoff.relocate();
    PoseBroadcast motion;
    auto pose = [&](float x) {
        if (!handoff.relocating()) motion.update(c, 100, false, false, x, 0, 0, 0);
    };
    pose(71);
    handoff.resume(c, 61000);
    pose(71);
    assert(!wire.count);
    handoff.loaded(c, 2000);
    pose(-8);
    assert(wire.count == 2 && c.inZone());
    assert(wire.field(0, 123, tt::dc::DistributedSmoothNode::k_setSmPosHpr).i16() == -80);
    wire.field(1, 123, tt::dc::DistributedSmoothNode::k_setSmStop);
    handoff.relocate();
    handoff.cancel();
    assert(!handoff.relocating());

    auto drop = [&](uint32_t destination) {
        enter(c, wire, 2000);
        c.forceReconnect("Wi-Fi down during departure");
        handoff.loaded(c, destination);
        handoff.resume(c, destination);
        assert(!wire.count && c.state_ == State::Backoff);
    };
    auto rejoin = [&]() {
        c.avatarId_ = 123;
        c.shardId_ = 321;
        c.setState(State::InZone);
    };
    for (uint32_t destination : {1000u, 2226u, 2520u, 2000u}) {
        drop(destination);
        rejoin();
        handoff.resume(c, destination);
        if (destination != 2000) {
            assert(c.changingZone() && c.targetZone_ == destination);
            c.handleInterestDone(c.quietCtx_, 3);
            c.handleInterestDone(c.zoneCtx_, 3);
            assert(wire.count == 4);
            auto location = wire.read(2, msg::CLIENT_OBJECT_LOCATION);
            assert(location.u32() == 123 && location.u32() == 321 && location.u32() == destination);
        }
        handoff.resume(c, destination);
        assert(c.inZone() && c.zoneId() == destination);
    }
    // Discard a stale load if the session, owning place or tutorial changed.
    for (int reason = 0; reason < 6; ++reason) {
        drop(1000);
        if (reason == 0) handoff.cancel(); // explicit relocation
        if (reason == 1) c.state_ = State::ChooseAvatar;
        if (reason == 2) c.state_ = State::Failed;
        if (reason == 3) c.tutorialZones_ = {62000, 62001, 62002, 62003};
        if (reason == 4) handoff.loaded(c, 62000);
        handoff.resume(c, reason == 5 ? 2226 : 1000);
        c.tutorialZones_.clear();
        rejoin();
        handoff.resume(c, 1000);
        assert(c.inZone() && !wire.count);
    }
}

static void goHome(Client& c, Wire& wire) {
    constexpr uint32_t manager = 500;
    auto reply = [&](uint32_t owner, uint32_t zone, int missing = 0) {
        uint8_t bytes[16];
        DatagramWriter w(bytes, sizeof(bytes));
        w.u16(msg::CLIENT_OBJECT_SET_FIELD);
        w.u32(manager);
        w.u16(tt::dc::EstateManager::k_setEstateZone);
        w.u32(owner);
        w.u32(zone);
        assert(w.ok());
        DatagramReader r(bytes, w.size() - missing);
        c.handleMessage(r);
        assert(r.ok() == (missing == 0));
    };
    enter(c, wire, 2000);
    assert(!c.requestHome());
    c.estateManagerDoId_ = manager;
    wire.reject = true;
    assert(!c.requestHome());
    wire.reject = false;
    reply(123, 61000);
    assert(c.inZone() && !wire.count);
    assert(c.requestHome() && c.requestHome() && wire.count == 1);
    assert(wire.field(0, manager, tt::dc::EstateManager::k_getEstateZone).u32() == 123);
    for (int missing = 1; missing <= 8; ++missing) reply(123, 61000, missing);
    reply(456, 61000);
    assert(c.inZone() && c.homePending_);
    reply(123, 61000);
    assert(c.changingZone() && c.targetZone_ == 61000 && !c.homePending_);
    c.handleInterestDone(c.quietCtx_, 3);
    c.handleInterestDone(c.zoneCtx_, 3);
    reply(123, 61000);
    assert(c.inZone() && c.zoneId() == 61000);

    // Duplicate taps must not renew the timeout. Also cross the millisecond
    // wrap and verify an expired answer cannot redirect the waiting Toon.
    for (uint32_t start : {10000u, 0xfffff000u}) {
        enter(c, wire, 2000);
        c.estateManagerDoId_ = manager;
        c.now_ = start;
        assert(c.requestHome());
        c.update(start + 14999);
        assert(c.requestHome() && wire.count == 1 && !c.takeHomeFailure());
        c.update(start + 15000);
        assert(!c.homePending_ && c.takeHomeFailure() && !c.takeHomeFailure());
        reply(123, 61000);
        assert(c.inZone() && c.zoneId() == 2000 && wire.count == 1);
        assert(c.requestHome() && wire.count == 2);
        reply(0, 0);
        assert(c.takeHomeFailure() && !c.homePending_);
        assert(c.requestHome());
        c.cancelHome();
        c.update(start + 30000);
        assert(!c.takeHomeFailure());
    }
    enter(c, wire, 2000);
    c.estateManagerDoId_ = manager;
    for (uint32_t zone : {0u, 1u, 1000u, 60999u, 1u << 20}) {
        assert(c.requestHome());
        reply(zone ? 123 : 0, zone);
        assert(c.inZone() && !c.homePending_);
    }
    assert(c.requestHome());
    c.cancelHome();
    reply(123, 61000);
    assert(c.inZone());
    assert(c.requestHome());
    assert(c.changeZone(1000));
    c.handleInterestDone(c.quietCtx_, 3);
    c.handleInterestDone(c.zoneCtx_, 3);
    reply(123, 61000);
    assert(c.inZone() && c.zoneId() == 1000);
    assert(c.requestHome());
    c.handleLeaving(manager);
    assert(!c.requestHome() && !c.homePending_);
    c.estateManagerDoId_ = manager;
    reply(123, 61000);
    assert(c.inZone() && c.zoneId() == 1000);
    assert(c.requestHome());
    c.forceReconnect("Go Home interrupted");
    assert(!c.homePending_);
}

static void poses(Client& c, Wire& wire) {
    enter(c, wire, 2000);
    PoseBroadcast motion;
    auto update = [&](uint32_t time, bool moving, float y, bool boat = false) {
        c.now_ = time;
        motion.update(c, time, moving, boat, 1, y, 0, 0);
    };
    auto stopped = [&](int first, int y) {
        auto pose = wire.field(first, 123, tt::dc::DistributedSmoothNode::k_setSmPosHpr);
        assert(pose.i16() == 10 && pose.i16() == y * 10);
        auto stop = wire.field(first + 1, 123, tt::dc::DistributedSmoothNode::k_setSmStop);
        assert(stop.remaining() == 2);
    };
    update(0, false, -20);
    stopped(0, -20);
    update(500, false, -20);
    assert(wire.count == 2);
    // Rejoin and land at rest without a single stick movement.
    motion.refresh();
    update(501, false, 72);
    stopped(2, 72);
    update(600, true, 73);
    update(799, true, 74);
    assert(wire.count == 5);
    update(800, true, 75);
    assert(wire.count == 6);
    // A door walk ends between regular samples. Retry a refused stop.
    wire.reject = true;
    update(830, false, 76);
    wire.reject = false;
    update(860, false, 76);
    stopped(6, 76);
    update(900, false, 76);
    assert(wire.count == 8);
    // A trip off the deck must send the world parent before ground coordinates.
    wire.reject = true;
    update(930, false, 3, true);
    wire.reject = false;
    update(950, false, 3, true);
    assert(wire.field(8, 123, tt::dc::DistributedNode::k_setParent).u32() == kParentDonaldsBoat);
    stopped(9, 3);
    motion.refresh();
    update(1000, false, 8);
    assert(wire.field(11, 123, tt::dc::DistributedNode::k_setParent).u32() == kParentRender);
    stopped(12, 8);
}

static void doors(Client& c, Wire& wire) {
    namespace door = tt::dc::DistributedDoor;
    enter(c, wire, 2520);
    auto generate = [&](uint32_t id, int missing = 0) {
        const auto& cls = *findClass(door::kClassId);
        uint8_t bytes[128], blank[64] = {};
        DatagramWriter w(bytes, sizeof(bytes));
        w.u16(msg::CLIENT_ENTER_OBJECT_REQUIRED_OTHER);
        w.u32(id);
        w.u32(c.shardId_);
        w.u32(c.zoneId());
        w.u16(cls.classId);
        for (int i = 0; i < cls.otherCount; ++i) {
            const auto field = requiredOther(cls)[i];
            if (field == door::k_setZoneIdAndBlock) {
                w.u32(c.zoneId());
                w.u32(20);
            } else {
                DatagramReader fieldData(blank, sizeof(blank));
                assert(skipField(fieldData, field));
                w.bytes(blank, fieldData.pos());
            }
        }
        w.u16(0);
        assert(w.ok());
        DatagramReader r(bytes, w.size() - missing);
        c.handleMessage(r);
        assert(r.ok() == !missing);
    };
    auto answer = [&](uint32_t id, bool reject) {
        uint8_t bytes[32];
        DatagramWriter w(bytes, sizeof(bytes));
        w.u16(msg::CLIENT_OBJECT_SET_FIELD);
        w.u32(id);
        w.u16(reject ? door::k_rejectEnter : door::k_setOtherZoneIdAndDoId);
        if (reject) w.i8(10);
        else { w.u32(2000); w.u32(602); }
        DatagramReader r(bytes, w.size());
        c.handleMessage(r);
        assert(r.ok() && !r.remaining());
    };
    generate(600, 1);
    generate(600, 4);
    assert(!c.knowsDoor(600));
    generate(600);
    generate(600);
    generate(601);
    assert(c.findDoor(20) == 600 && c.numDoors_ == 2);
    Client::DoorReply reply{};
    answer(601, false);
    assert(!c.takeDoorAnswer(600, false, reply));
    assert(c.takeDoorAnswer(600, true, reply) && reply.rejected && reply.rejectCode == Client::kDoorInterrupted);
    answer(600, true);
    assert(c.takeDoorAnswer(600, false, reply) && reply.rejected && reply.rejectCode == 10);
    answer(600, false);
    assert(c.takeDoorAnswer(600, true, reply) && !reply.rejected && reply.otherDoId == 602);
    assert(c.changeZone(2000));
    c.queueDoorExit(reply.otherDoId);
    c.update(11500); // exit movie already over before interest acknowledgement
    assert(wire.count == 2);
    c.handleInterestDone(c.quietCtx_, 3);
    c.handleInterestDone(c.zoneCtx_, 3);
    c.update(11510);
    assert(wire.count == 4);
    generate(602);
    wire.reject = true;
    c.update(11520);
    wire.reject = false;
    c.update(11530);
    c.update(11540);
    assert(wire.count == 5 && !wire.field(4, 602, door::k_requestExit).remaining());
    c.queueDoorExit(603);
    assert(c.changeZone(2520));
    assert(!c.pendingDoorExit_);
    c.queueDoorExit(604);
    c.forceReconnect("sleep at the HQ door");
    assert(!c.pendingDoorExit_);
    assert(c.takeDoorAnswer(600, false, reply) && reply.rejected);
}

static void initialParent(Client& c, Wire& wire) {
    enter(c, wire, 2000);
    c.setState(State::EnterZone);
    c.zoneReadyMs_ = c.now_;
    c.uberDone_ = c.zoneDone_ = c.timeSynced_ = true;
    wire.reject = true;
    c.update(10010);
    assert(c.state_ == State::EnterZone && !wire.count);
    wire.reject = false;
    PoseBroadcast motion;
    motion.update(c, 10015, false, false, 1, 2, 3, 0);
    assert(!wire.count);
    c.update(10020);
    assert(c.inZone() && wire.count == 1);
    assert(wire.field(0, 123, tt::dc::DistributedNode::k_setParent).u32() == kParentRender);
    motion.update(c, 10020, false, false, 1, 2, 3, 0);
    assert(wire.field(1, 123, tt::dc::DistributedSmoothNode::k_setSmPosHpr).i16() == 10);
    assert(wire.field(2, 123, tt::dc::DistributedSmoothNode::k_setSmStop).remaining() == 2);
    c.update(10300);
    assert(wire.count == 3);
}

static void busyStreet(Client& c, Wire& wire) {
    const uint16_t visible[] = {2200, 2225, 2226};
    for (int accepted : {0, 1}) {
        enter(c, wire, 2225);
        const uint32_t previous = c.zoneCtx_;
        wire.rejectAt = accepted;
        assert(!c.changeStreetCell(2226, visible, 3));
        assert(c.zoneId() == (accepted ? 2226u : 2225u));
        assert(c.zoneCtx_ == previous && wire.count == accepted);
        wire.rejectAt = -1;
        assert(c.changeStreetCell(2226, visible, 3));
        assert(c.changeStreetCell(2226, visible, 3));
        assert(wire.count == 2);
        auto location = wire.read(0, msg::CLIENT_OBJECT_LOCATION);
        assert(location.u32() == 123 && location.u32() == 321 && location.u32() == 2226);
        auto pvs = wire.read(1, msg::CLIENT_ADD_INTEREST_MULTIPLE);
        assert(pvs.u32() == c.zoneCtx_);
        pvs.u16();
        assert(pvs.u32() == 321 && pvs.u16() == 3);
        assert(pvs.u32() == 2200 && pvs.u32() == 2226 && pvs.u32() == 2225);
        assert(pvs.ok() && !pvs.remaining());
    }
    // A late street acknowledgement cannot complete a destination whose
    // interest failed to queue after the quiet zone.
    const auto oldStreet = c.zoneCtx_;
    assert(c.changeZone(2000));
    wire.rejectAt = wire.count + 1;
    c.handleInterestDone(c.quietCtx_, 3);
    c.handleInterestDone(oldStreet, 3);
    assert(c.changingZone());
    wire.rejectAt = -1;
    enter(c, wire, 2225);
    assert(c.changeStreetCell(2226, visible, 3));
    // Same cell, new sight lines. A newer move replaces a blocked update.
    wire.rejectAt = wire.count;
    assert(!c.changeStreetCell(2226, visible, 2));
    wire.rejectAt = -1;
    assert(c.changeStreetCell(2227, visible, 3));
    auto pvs = wire.read(3, msg::CLIENT_ADD_INTEREST_MULTIPLE);
    assert(pvs.u32() == c.zoneCtx_);
    pvs.u16();
    assert(pvs.u32() == 321 && pvs.u16() == 4);
    assert(pvs.u32() == 2200 && pvs.u32() == 2227 && pvs.u32() == 2225 && pvs.u32() == 2226);
    assert(wire.count == 4 && pvs.ok() && !pvs.remaining());
    for (bool disconnect : {false, true}) {
        enter(c, wire, 2226);
        wire.reject = true;
        assert(!c.changeStreetCell(2226, visible, 3));
        wire.reject = false;
        if (disconnect) c.forceReconnect("Wi-Fi down on street");
        else assert(c.changeZone(2000));
        assert(!c.streetInterestRetry_);
    }
}

static void travel(Client& c, Wire& wire) {
    // The scene changes before the first quiet-zone interest is acknowledged.
    // A dying district must not reattach the new street's PVS to the old hood.
    constexpr uint32_t visible[] = {2200, 2225, 2226};
    for (bool afterQuiet : {false, true}) {
        enter(c, wire, 2000);
        auto& district = c.districts_[0];
        district.doId = c.shardId_;
        district.active = true;
        assert(c.changeZone(2226, visible, 3));
        if (afterQuiet) c.handleInterestDone(c.quietCtx_, 3);
        c.handleLeaving(district.doId);
        assert(c.state_ == State::Backoff && !c.avatarId_ && !c.shardId_);
        assert(c.zoneId() == 2226);
        wire.count = 0;
        district.active = district.available = true;
        district.doId = 654;
        c.avatarId_ = 123;
        c.ownerReceived_ = true;
        c.state_ = State::EnterZone;
        c.maybePickDistrict();
        assert(wire.count == 3);
        auto location = wire.read(0, msg::CLIENT_OBJECT_LOCATION);
        assert(location.u32() == 123 && location.u32() == 654 && location.u32() == 2226);
        auto pvs = wire.read(2, msg::CLIENT_ADD_INTEREST_MULTIPLE);
        pvs.u32();
        pvs.u16();
        assert(pvs.u32() == 654 && pvs.u16() == 3);
        assert(pvs.u32() == 2200 && pvs.u32() == 2226 && pvs.u32() == 2225);
        assert(pvs.ok() && !pvs.remaining());
    }
    enter(c, wire, 2226);
    assert(c.changeZone(2000));
    c.forceReconnect("sleep before quiet zone");
    assert(c.zoneId() == 2000 && !c.numVisZones_);
    enter(c, wire, 2000);
    assert(c.changeZone(62000));
    c.forceReconnect("lost trolley");
    assert(c.zoneId() == 2000 && !c.numVisZones_);
}

static void spawn(Client& c, uint32_t id) {
    const auto& cls = *findClass(tt::dc::DistributedToon::kClassId);
    uint8_t bytes[8192], blank[1024] = {};
    DatagramWriter w(bytes, sizeof(bytes));
    w.u16(msg::CLIENT_ENTER_OBJECT_REQUIRED);
    w.u32(id);
    w.u32(c.shardId_);
    w.u32(c.zoneId());
    w.u16(cls.classId);
    for (int i = 0; i < cls.otherCount; ++i) {
        DatagramReader field(blank, sizeof(blank));
        assert(skipField(field, requiredOther(cls)[i]));
        w.bytes(blank, field.pos());
    }
    assert(w.ok());
    DatagramReader r(bytes, w.size());
    c.handleMessage(r);
    assert(r.ok() && !r.remaining() && c.findToon(id));
}

static void friends(Client& c, Wire& wire) {
    namespace toon = tt::dc::DistributedToon;
    enter(c, wire, 2000);
    auto field = [&](uint32_t id, uint16_t number, auto write) {
        uint8_t bytes[128];
        DatagramWriter w(bytes, sizeof(bytes));
        w.u16(msg::CLIENT_OBJECT_SET_FIELD);
        w.u32(id);
        w.u16(number);
        write(w);
        DatagramReader r(bytes, w.size());
        c.handleMessage(r);
        return r.ok() && !r.remaining();
    };
    auto list = [&] {
        return field(123, toon::k_setFriendsList, [](auto& w) {
            w.u16(5);
            w.u32(456);
            w.u8(1);
        });
    };
    assert(list() && !c.findFriend(456)->nearby);
    spawn(c, 456);
    assert(c.findFriend(456)->nearby && !c.findFriend(456)->hasName);
    assert(field(456, toon::k_setName, [](auto& w) { w.string("Walker"); }));
    assert(field(456, toon::k_setDNAString, [&](auto& w) { w.blob(c.cfg_.dna, kDnaSize); }));
    const FriendInfo& peer = *c.findFriend(456);
    assert(peer.hasName && !strcmp(peer.name, "Walker"));
    assert(peer.hasDna && !memcmp(peer.dna, c.cfg_.dna, kDnaSize));
    assert(list() && peer.nearby && peer.hasDna); // list after peer
    assert(!field(123, toon::k_setFriendsList, [](auto& w) { w.u16(5); w.u32(456); }));
    assert(c.findFriend(456) && peer.hasName && peer.hasDna);
    c.handleLeaving(456);
    assert(!peer.nearby && peer.hasName && peer.hasDna);
    assert(field(123, toon::k_setFriendsList, [](auto& w) {
        w.u16(10);
        w.u32(678);
        w.u8(1);
        w.u32(456);
        w.u8(0);
    }));
    assert(!c.findFriend(678)->hasName && !c.findFriend(678)->hasDna);
    assert(!c.findFriend(456)->nearby && !c.findFriend(456)->code);
    assert(c.findFriend(456)->hasDna && !strcmp(c.findFriend(456)->name, "Walker"));
    assert(list() && !c.findFriend(678) && peer.hasName && peer.hasDna);
    spawn(c, 456);
    assert(field(456, toon::k_setName, [](auto& w) { w.string("Skipper"); }));
    assert(peer.nearby && !strcmp(peer.name, "Skipper"));
    c.friends_.managerId = 777;
    assert(c.requestFriend(456));
    assert(c.changeZone(2226));
    assert(!peer.nearby && c.friendRequest().state == RequestState::WentAway);
    assert(!c.sendWhisperSC(456, 1));
    c.forceReconnect("fresh friends list");
    assert(!c.findFriend(456));
}

static void whispers(Client& c, Wire& wire) {
    static_assert(sizeof(FriendEvent) == 8);
    enter(c, wire, 2000);
    spawn(c, 456);
    spawn(c, 457);
    c.friends_.logSerial = 65534;
    auto receive = [&](uint32_t id, uint16_t index) {
        uint8_t bytes[32];
        DatagramWriter w(bytes, sizeof(bytes));
        w.u16(msg::CLIENT_OBJECT_SET_FIELD);
        w.u32(c.avatarId_);
        w.u16(tt::dc::DistributedToon::k_setWhisperSCFrom);
        w.u32(id);
        w.u16(index);
        DatagramReader r(bytes, w.size());
        c.handleMessage(r);
        assert(r.ok() && !r.remaining());
    };
    receive(456, 17);
    assert(c.sendWhisperSC(456, 18));
    receive(457, 19);
    FriendEvent event;
    assert(c.pollFriendEvent(event));
    const Whisper* first = c.whisperFor(event);
    assert(first && first->fromId == 456 && first->index == 17);
    assert(c.pollFriendEvent(event));
    const Whisper* second = c.whisperFor(event);
    assert(second && second->fromId == 457 && second->index == 19);
    assert(!c.pollFriendEvent(event));

    // A burst larger than both rings must not replay stale slots.
    for (int i = 0; i < 41; ++i) receive(456, i);
    int seen = 0, next = 41 - kWhisperLogLen;
    while (c.pollFriendEvent(event)) {
        ++seen;
        if (const Whisper* w = c.whisperFor(event)) assert(w->index == next++);
    }
    assert(seen == 32 && next == 41);
}

static void badges(Client& c, Wire& wire) {
    namespace manager = tt::dc::TTPlatformManager;
    enter(c, wire, 2000);
    c.cfg_.badges = true;
    auto send = [&] {
        c.now_ += kPlatformFlushMs;
        c.platformUpdate();
    };
    auto answer = [&](uint32_t id, uint8_t value) {
        uint8_t bytes[32];
        DatagramWriter w(bytes, sizeof(bytes));
        w.u16(msg::CLIENT_OBJECT_SET_FIELD);
        w.u32(kPlatformManagerId);
        w.u16(manager::k_setPlatforms);
        w.u16(4);
        w.u32(id);
        w.u16(1);
        w.u8(value);
        DatagramReader r(bytes, w.size());
        c.handleMessage(r);
        assert(r.ok() && !r.remaining());
    };
    auto requested = [&](int index, uint32_t id) {
        auto r = wire.field(index, kPlatformManagerId, manager::k_requestPlatforms);
        assert(r.u16() == 4 && r.u32() == id && r.ok() && !r.remaining());
    };

    send();
    assert(wire.field(0, kPlatformManagerId, manager::k_setMyPlatform).u8() == kPlatformN3ds);
    spawn(c, 456);
    send();
    requested(1, 456);
    answer(456, kPlatformWeb);
    assert(c.badgePlatformFor(456) == kPlatformWeb);
    answer(456, kPlatformVr);
    assert(c.badgePlatformFor(456) == kPlatformVr);
    c.handleLeaving(456);
    answer(456, kPlatformMac); // late push, no longer in interest
    assert(c.badgePlatformFor(456) == kPlatformUnknown);
    spawn(c, 456);
    answer(456, kPlatformWindows);
    assert(c.badgePlatformFor(456) == kPlatformUnknown);
    answer(456, kPlatformUnknown); // previous connection's logout push
    send();
    requested(2, 456);
    answer(456, kPlatformAndroid);
    assert(c.badgePlatformFor(456) == kPlatformAndroid);
    spawn(c, 456); // duplicate generate within the same interest
    send();
    assert(wire.count == 3);
    c.dropZoneObjects();
    assert(c.badgePlatformFor(456) == kPlatformUnknown);
    spawn(c, 555);
    c.handleLeaving(555); // before flush
    spawn(c, 789);
    wire.reject = true;
    send();
    wire.reject = false;
    send();
    requested(3, 789);
    send();
    assert(wire.count == 4);

    // The server keeps only 256 watches per viewer. Other players leave
    // interest without logging out, while a stationary peer stays visible.
    enter(c, wire, 2000);
    c.cfg_.badges = true;
    send();
    spawn(c, 456);
    send();
    answer(456, kPlatformWeb);
    for (uint32_t id = 1000; id < 1255; ++id) {
        wire.count = 0;
        spawn(c, id);
        send();
        requested(0, id);
        c.handleLeaving(id);
    }
    wire.count = 0;
    // Rollover is demand driven. Fill the remaining 47 Toon slots. If
    // the write fails, only the new ids should reject pushes until retry.
    send();
    assert(!wire.count);
    for (int i = 1; i < kMaxRemoteToons; ++i) spawn(c, 2000 + i);
    wire.reject = true;
    send();
    wire.reject = false;
    assert(!wire.count);
    answer(456, kPlatformVr);
    answer(2001, kPlatformMac);
    assert(c.badgePlatformFor(456) == kPlatformVr && !c.badgePlatformFor(2001));
    c.platformUpdate();
    assert(!wire.count); // rejected requests still observe the throttle
    send();
    auto r = wire.field(0, kPlatformManagerId, manager::k_requestPlatforms);
    assert(r.u16() == kMaxRemoteToons * 4 && r.u32() == 456);
    for (int i = 1; i < kMaxRemoteToons; ++i) assert(r.u32() == 2000u + i);
    assert(r.ok() && !r.remaining());
    answer(456, kPlatformWeb);
    answer(2001, kPlatformMac);
    assert(c.badgePlatformFor(456) == kPlatformWeb && c.badgePlatformFor(2001) == kPlatformMac);
    send();
    assert(wire.count == 1);
    c.handleLeaving(2001);
    spawn(c, 2001);
    send();
    requested(1, 2001);
}

static void board(Client& c, Wire& wire) {
    namespace g = tt::groups;
    enter(c, wire, 2000);
    c.cfg_.groups = true;
    auto context = [&](int i, uint32_t hood) {
        auto r = wire.field(i, g::kManagerDoId, g::kSetContext);
        assert(r.u32() == hood && r.u32() == c.shardId_ && r.u8() == g::activityFor(c.zoneId()));
        assert(r.u16() == 0 && !r.remaining() && r.ok());
    };
    auto done = [&] {
        c.handleInterestDone(c.quietCtx_, 3);
        wire.count = 0;
        c.handleInterestDone(c.zoneCtx_, 3);
        assert(c.inZone());
    };
    c.groupsWatch(true);
    context(0, 2000);
    assert(!wire.field(1, g::kManagerDoId, g::kRequestBoard).remaining());
    c.groups_.awaitFriend = 456;
    c.groups_.hoodFallback = 1000;
    assert(c.changeZone(2226));
    c.groupsWatch(false); // page closes before our new interest is ready
    done();
    // Crossing a tunnel bypasses the map request. A late friend reply
    // must not queue another trip from the newly loaded street.
    c.friends_.teleport = {true, 456, 1, c.shardId_, 1000, 1105, c.now_};
    c.groupsOnTeleportResult();
    uint32_t redirected = 0;
    bool fromMap = false;
    assert(!c.groupsTakeTravel(redirected, fromMap));
    assert(wire.count == 1 && !wire.field(0, g::kManagerDoId, g::kStopBoard).remaining());
    c.groupsWatch(false);
    assert(wire.count == 1);
    wire.reject = true;
    c.groupsWatch(true);
    assert(!c.groups_.subscribed);
    wire.reject = false;
    c.update(++c.now_);
    context(1, 2000);
    assert(!wire.field(2, g::kManagerDoId, g::kRequestBoard).remaining());
    assert(c.changeZone(1000));
    done();
    context(0, 1000); // the open page has a new place but the same subscription
    assert(wire.count == 1 && c.groups_.subscribed);
    wire.reject = true;
    c.groupsWatch(false);
    wire.reject = false;
    c.update(++c.now_);
    c.update(++c.now_);
    assert(wire.count == 2 && !wire.field(1, g::kManagerDoId, g::kStopBoard).remaining());
}

static void joinTravel(Client& c, Wire& wire) {
    namespace g = tt::groups;
    auto setup = [&] {
        enter(c, wire, 2000);
        c.cfg_.groups = true;
        c.groupsWatch(true);
        g::GroupView group;
        group.id = 79;
        group.shard = c.shardId_;
        group.hood = 1000;
        group.leader = group.members[0] = 456;
        group.memberCount = 1;
        group.maxSize = 4;
        c.groups_.upsert(group);
        wire.count = 0;
    };
    auto join = [&] { c.groupsCommand(g::kCmdJoin, 0, 0, 79); };
    auto reply = [&](uint8_t code = g::kOk, uint32_t id = 79) {
        uint8_t bytes[32];
        DatagramWriter w(bytes, sizeof(bytes));
        w.u16(msg::CLIENT_OBJECT_SET_FIELD);
        w.u32(g::kManagerDoId);
        w.u16(g::kResult);
        w.u8(g::kOpJoin);
        w.u8(code);
        w.u32(id);
        DatagramReader r(bytes, w.size());
        c.handleMessage(r);
        assert(r.ok() && !r.remaining());
    };
    uint32_t zone = 0;
    bool fromMap = false;
    setup();
    join();
    assert(wire.field(0, g::kManagerDoId, g::kJoinGroup).u32() == 79);
    assert(c.changeZone(2226));
    c.handleInterestDone(c.quietCtx_, 3);
    c.handleInterestDone(c.zoneCtx_, 3);
    assert(c.inZone() && c.zoneId() == 2226);
    reply(); // already through the tunnel before the Join result arrived
    assert(!c.groupsTakeTravel(zone, fromMap) && !c.groups_.awaitFriend);

    setup();
    join();
    c.groupsCancelTravel(); // the map wins even before changeZone
    join(); // the protocol cannot distinguish two requests for the same group
    assert(wire.count == 1);
    reply();
    assert(!c.groupsTakeTravel(zone, fromMap));
    join();
    assert(wire.count == 2);
    reply();
    assert(c.groupsTakeTravel(zone, fromMap) && zone == 1000 && fromMap);
    reply(); // duplicate success
    assert(!c.groupsTakeTravel(zone, fromMap));

    setup();
    wire.reject = true;
    join();
    wire.reject = false;
    reply();
    assert(!wire.count && !c.groupsTakeTravel(zone, fromMap));
    join();
    reply(g::kErrInGroup, 55); // this error carries the other group's ID
    reply();
    assert(!c.groupsTakeTravel(zone, fromMap));
    join();
    reply(g::kOk, 80);
    assert(!c.groupsTakeTravel(zone, fromMap));
    reply();
    assert(c.groupsTakeTravel(zone, fromMap) && zone == 1000 && fromMap);

    setup();
    spawn(c, 456);
    c.friends_.numFriends = 1;
    c.friends_.list[0].doId = 456;
    join();
    c.groupsCancelTravel();
    reply();
    assert(wire.count == 1 && !c.groups_.awaitFriend);
    join();
    reply();
    assert(wire.field(2, 456, tt::dc::DistributedToon::k_teleportQuery).u32() == c.avatarId());
    c.friends_.teleport = {true, 456, 1, c.shardId_, 1000, 1105, c.now_};
    c.groupsOnTeleportResult();
    assert(c.groupsTakeTravel(zone, fromMap) && zone == 1105 && !fromMap);

    setup();
    join();
    c.forceReconnect("lost Join response");
    setup();
    reply();
    assert(!c.groupsTakeTravel(zone, fromMap));
    join();
    assert(wire.count == 1);
    assert(c.changeZone(2226));
    reply(); // received while in the quiet zone
    assert(!c.groupsTakeTravel(zone, fromMap));
}

static void replacement(Client& c, Wire& wire) {
    auto roster = [&](uint32_t id) {
        // Same slot on both logins. Only the avatar ID identifies our Toon.
        uint8_t bytes[128];
        DatagramWriter w(bytes, sizeof(bytes));
        w.u16(4 + 2 + 4 + 2 + kDnaSize + 2);
        w.u32(id);
        w.string("Toon");
        w.u16(kDnaSize);
        w.bytes(c.cfg_.dna, kDnaSize);
        w.u8(0);
        w.u8(0);
        c.setState(State::AvatarList);
        DatagramReader r(bytes, w.size());
        c.handleLoginManagerField(r, tt::dc::AstronLoginManager::k_avatarListResponse);
        assert(r.ok() && !r.remaining() && c.avatarInSlot(0)->id == id);
    };
    enter(c, wire, 2226);
    c.cfg_.manualAvatar = c.cfg_.groups = true;
    c.rejoinAvatarId_ = c.newAvatarId_ = c.avatarId_;
    c.numVisZones_ = 3;
    c.tutorialDone_ = c.skipTutorialSent_ = true;
    c.pendingAckAvId_ = 123;
    c.setPendingTypedName("Old Toon");
    c.groups_.watchWanted = c.groups_.subscribed = true;
    c.groups_.awaitFriend = 555;
    c.friends_.numFriends = 1;
    c.forceReconnect("rejoin same Toon");
    roster(123);
    assert(c.avatarId() == 123 && c.state_ == State::PlayAvatar);
    assert(c.zoneId() == 2226 && c.numVisZones_ == 3 && c.tutorialDone_);
    assert(c.groups_.watchWanted && !c.groups_.subscribed && !c.groups_.awaitFriend);
    c.forceReconnect("replacement Toon");
    wire.count = 0;
    roster(456);
    assert(c.avatarListReady() && !c.avatarId() && !wire.count);
    assert(c.zoneId() == kTtcPlayground && !c.numVisZones_);
    assert(!c.tutorialDone_ && !c.skipTutorialSent_ && !c.newAvatarId_);
    assert(!c.pendingNameAction_ && !c.pendingAckAvId_);
    assert(!c.groups_.watchWanted && !c.friends_.numFriends);
    assert(!c.chooseAvatar(123) && c.chooseAvatar(456));
    c.ownTutorialAck_ = 0;
    assert(c.tutorialHoldsZone());
    assert(c.avatarId() == 456 && c.groups_.selfId != 123);
    c.state_ = State::EnterZone;
    c.shardId_ = 654;
    c.enterZone();
    assert(!c.relocatedZone_); // tutorial owns the place from this point

    // The world is showing Tutorial Terrace. Its dynamic zone is already
    // gone by the time we learn that the new Toon finished the tutorial.
    c.tutorialZones_ = {62000, 62001, 62002, 62003};
    c.state_ = State::InZone;
    c.cfg_.zoneId = c.tutorialZones_.street;
    c.forceReconnect("lost tutorial Toon");
    assert(!c.tutorialZones_.active() && c.zoneId() == kTtcPlayground);
    roster(789);
    assert(c.avatarListReady() && c.chooseAvatar(789));
    c.ownTutorialAck_ = 1;
    assert(!c.tutorialHoldsZone());
    c.state_ = State::EnterZone;
    c.shardId_ = 654;
    c.enterZone();
    uint32_t relocated = 0;
    assert(!c.takeRelocation(&relocated));
    c.setState(State::InZone);
    assert(c.takeRelocation(&relocated) && relocated == kTtcPlayground);
    assert(!c.takeRelocation(&relocated));
}

static void trolleyPurchase() {
    static Client c;
    Wire wire;
    namespace pm = tt::dc::PurchaseManager;
    auto generate = [&](uint32_t id, uint32_t owner, int round = -1, uint32_t first = 123) {
        uint8_t data[96];
        DatagramWriter w(data, sizeof(data));
        w.u16(msg::CLIENT_ENTER_OBJECT_REQUIRED);
        w.u32(id);
        w.u32(c.shardId_);
        w.u32(c.zoneId());
        w.u16(owner ? tt::dc::NewbiePurchaseManager::kClassId : pm::kClassId);
        for (uint32_t player : {first, 456u, 789u, 0u}) w.u32(player);
        w.u16(owner ? 0 : 8);
        if (!owner) { w.u32(456); w.u32(first); }
        w.u32(7); // four scores
        w.u32(0); // money
        w.u32(0); // states
        w.i16(0);
        w.i8(round);
        w.u16(0); // votes
        if (owner) w.u32(owner);
        assert(w.ok());
        DatagramReader r(data, w.size());
        c.handleMessage(r);
        assert(r.ok() && !r.remaining());
    };
    // DistributedMinigameAI creates one manager per first ride, then a
    // shared manager with the same roster but excluding those riders.
    enter(c, wire, 62000);
    generate(910, 123);
    generate(911, 456);
    generate(912, 0);
    assert(c.purchase() && c.purchase()->doId == 910);
    Event ev;
    int opened = 0;
    while (c.pollEvent(ev)) {
        if (ev.type == EventType::PurchaseUp) {
            assert(ev.doId == 910);
            ++opened;
        }
    }
    assert(opened == 1);
    c.handleLeaving(911);
    assert(c.sendPurchaseExit() && c.sendPurchaseInventory());
    wire.field(0, 910, pm::k_requestExit);
    wire.field(1, 910, pm::k_setInventory);
    c.handleLeaving(910);
    assert(!c.purchase());

    enter(c, wire, 62000);
    c.avatarId_ = 789;
    generate(912, 0);
    generate(910, 123);
    assert(c.purchase() && c.purchase()->doId == 912);
    enter(c, wire, 62000);
    generate(913, 0, -1, 888); // absent from the roster
    generate(914, 0, 5); // last metagame round splits first rides again
    assert(!c.purchase());
    generate(915, 0, 4);
    assert(c.purchase() && c.purchase()->doId == 915);
}

static void busyBoard(Client& c, Wire& wire) {
    namespace g = tt::groups;
    enter(c, wire, 2000);
    c.cfg_.groups = true;
    c.groupsWatch(true);
    auto receive = [&](uint32_t version, int rows, bool joined) {
        uint8_t bytes[8192];
        DatagramWriter w(bytes, sizeof(bytes));
        w.u16(msg::CLIENT_OBJECT_SET_FIELD);
        w.u32(g::kManagerDoId);
        w.u16(rows == 1 ? g::kGroupChanged : g::kSetBoard);
        w.u32(version);
        if (rows != 1) w.u16(rows * 26); // one member per group
        for (int i = 0; i < rows; ++i) {
            g::GroupView group{};
            group.id = rows == 1 ? 200 : i + 1;
            group.leader = group.members[0] = joined && group.id == 200 ? c.avatarId() : 1000 + i;
            group.memberCount = 1;
            group.maxSize = 4;
            g::writeGroup(w, group);
        }
        assert(w.ok());
        DatagramReader r(bytes, w.size());
        c.handleMessage(r);
        assert(r.ok() && !r.remaining());
        assert(c.groups_.count == g::kMaxGroups);
    };
    // The server sorts oldest first. A newly created group may arrive last.
    receive(1, 199, false);
    assert(!c.groups_.own());
    receive(2, 1, true);
    assert(c.groups_.own() && c.groups_.own()->id == 200);
    receive(3, 200, true);
    assert(c.groups_.own() && c.groups_.own()->id == 200);
    int order[g::kMaxGroups];
    assert(c.groups_.rows(order) == g::kMaxGroups && c.groups_.groups[order[0]].id == 200);
    receive(4, 200, false);
    assert(!c.groups_.own());
    wire.count = 0;
    c.groupsCommand(g::kCmdJoin, 0, 0, 200); // no longer visible
    c.groupsCommand(g::kCmdLeave, 0, 0, 200);
    assert(!wire.count);
    c.groupsCommand(g::kCmdJoin, 0, 0, 1);
    assert(wire.field(0, g::kManagerDoId, g::kJoinGroup).u32() == 1);
    receive(5, 200, true);
    c.groupsCommand(g::kCmdLeave, 0, 0, 1); // stale queued leave
    c.groupsCommand(g::kCmdJoin, 0, 0, 1);
    assert(wire.count == 1);
    c.groupsCommand(g::kCmdLeave, 0, 0, 200);
    assert(!wire.field(1, g::kManagerDoId, g::kLeaveGroup).remaining());
}

int main() {
    static Client c;
    Wire wire;
    beforeQuiet(c, wire);
    goHome(c, wire);
    poses(c, wire);
    doors(c, wire);
    initialParent(c, wire);
    busyStreet(c, wire);
    travel(c, wire);
    friends(c, wire);
    whispers(c, wire);
    badges(c, wire);
    board(c, wire);
    joinTravel(c, wire);
    replacement(c, wire);
    trolleyPurchase();
    busyBoard(c, wire);
    puts("Gameplay interop checks passed");
}
