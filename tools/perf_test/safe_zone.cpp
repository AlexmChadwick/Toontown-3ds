// Exercise the real management generate and place-interest paths without a server.
#include <cassert>
#include <cstdio>
#define private public
#include "net/client.h"
#undef private
#include "net/connection.h"
#include "net/msg_types.h"

using namespace tt::net;
namespace manager = tt::dc::SafeZoneManager;

struct Capture : Transport {
    void connect(const char*, uint16_t) override {}
    void disconnect() override {}
    Status status() const override { return Status::Connected; }
    uint32_t session() const override { return 1; }
    const char* lastError() const override { return ""; }
    int recvMessage(uint8_t*, uint32_t) override { return 0; }
    void setHeartbeat(bool) override {}

    int enters = 0, exits = 0, grabs = 0, disconnects = 0, exitsAtDisconnect = 0;
    uint32_t lastManager = 0;
    bool reject = false;
    bool sendMessage(const uint8_t* msg, uint32_t len) override {
        DatagramReader r(msg, len);
        const auto type = r.u16();
        if (type == msg::CLIENT_DISCONNECT) {
            ++disconnects;
            exitsAtDisconnect = exits;
        }
        if (type != msg::CLIENT_OBJECT_SET_FIELD) return true;
        const uint32_t id = r.u32();
        const uint16_t field = r.u16();
        if (id == 123 || id == 124) return true; // owner setParent
        assert(id && r.ok() && !r.remaining());
        if (reject) return false;
        if (field == tt::dc::DistributedTreasure::k_requestGrab) {
            assert(id == 777);
            ++grabs;
            return true;
        }
        lastManager = id;
        if (field == manager::k_enterSafeZone) ++enters;
        else {
            assert(field == manager::k_exitSafeZone);
            ++exits;
        }
        return true;
    }
};

int main() {
    static Client c;
    Capture out;
    c.transport_ = &out;
    auto session = [&] {
        c.resetWorld();
        c.avatarId_ = 123;
        c.shardId_ = 456;
        c.session_ = 1;
        c.cfg_.zoneId = 2000;
        c.state_ = State::EnterZone;
        c.timeSynced_ = true;
        c.zoneReadyMs_ = 1;
    };
    auto generate = [&](uint32_t id, uint32_t shard = 456, uint32_t zone = 2) {
        uint8_t bytes[16];
        DatagramWriter w(bytes, sizeof(bytes));
        w.u16(msg::CLIENT_ENTER_OBJECT_REQUIRED);
        w.u32(id);
        w.u32(shard);
        w.u32(zone);
        w.u16(manager::kClassId);
        assert(w.ok());
        DatagramReader r(bytes, w.size());
        c.handleMessage(r);
        assert(r.ok() && !r.remaining());
    };
    auto travel = [&](uint32_t zone) {
        assert(c.changeZone(zone));
        const int before = out.enters;
        c.handleInterestDone(c.quietCtx_, 3);
        assert(out.enters == before && !c.inZone());
        c.handleInterestDone(c.zoneCtx_, 3);
        assert(c.inZone() && c.zoneId() == zone);
    };
    session();
    c.ownStats_.hp = -1;
    generate(901);
    assert(!out.enters);
    c.maybeFinishEnterZone();
    assert(c.inZone() && out.enters == 1 && out.lastManager == 901);
    generate(901);
    c.update(30001);
    assert(c.ownStats().hp == -1); // only the AI can grant Laff
    c.ownStats_.hp = 0;
    c.ownStats_.maxHp = 42;
    assert(c.sendRequestGrab(777) && out.grabs == 1 && !c.ownStats().hp);
    assert(out.enters == 1 && !out.exits);
    travel(2521); // playground interior
    assert(out.enters == 1 && out.exits == 1);
    travel(2000);
    assert(out.enters == 2 && out.exits == 1);
    travel(2226);
    assert(out.enters == 2 && out.exits == 2);
    assert(c.changeStreetCell(2225, nullptr, 0));
    travel(2605);
    travel(11000);
    travel(10500);
    travel(62000);
    travel(20000);
    travel(7000);
    travel(22521);
    assert(out.enters == 2 && out.exits == 2);

    // A minigame and purchase manager can overlap in the trolley instance.
    travel(62000);
    uint8_t empty[1] = {};
    DatagramReader fields(empty, 0);
    assert(c.handleMinigameEnter(910, tt::dc::DistributedCatchGame::kClassId, fields, nullptr, 0, false));
    assert(c.handlePurchaseEnter(911, tt::dc::PurchaseManager::kClassId, fields, nullptr, 0, false));
    c.handleLeaving(910);
    c.handleLeaving(911);
    assert(out.enters == 2 && out.exits == 2);

    const unsigned playgrounds[] = {1000, 2000, 3000, 4000, 5000, 6000, 8000, 9000, 17000, 22000, 23000};
    for (unsigned zone : playgrounds) {
        const int before = out.enters;
        travel(zone);
        generate(901);
        assert(out.enters == before + 1 && out.exits == before && out.lastManager == 901);
    }
    c.handleLeaving(901);
    out = Capture{};
    travel(2100);
    travel(2000);
    generate(902, 457);
    generate(902, 456, 2000);
    assert(!out.enters && !out.exits);
    generate(902); // late replacement
    generate(902);
    assert(out.enters == 1 && out.lastManager == 902);
    c.handleLeaving(901); // stale removal
    travel(2301);
    assert(out.exits == 1 && out.lastManager == 902);

    session();
    c.maybeFinishEnterZone();
    assert(c.inZone() && out.enters == 1);
    out.reject = true;
    generate(903);
    assert(out.enters == 1);
    out.reject = false;
    c.update(31000);
    c.update(32000);
    assert(out.enters == 2 && out.lastManager == 903);
    out.reject = true;
    assert(c.changeZone(2200));
    assert(out.exits == 1);
    out.reject = false;
    c.update(32001);
    assert(out.exits == 2);
    c.handleInterestDone(c.quietCtx_, 3);
    c.handleInterestDone(c.zoneCtx_, 3);
    assert(out.exits == 2 && c.inZone());

    travel(2000);
    c.disconnect();
    c.disconnect();
    assert(out.enters == 3 && out.exits == 3 && out.disconnects == 1 && out.exitsAtDisconnect == 3);
    assert(!c.safeZoneManagerId_ && !c.safeZoneEntered_ && !c.safeZoneRetry_);
    session();
    c.avatarId_ = 124;
    c.shardId_ = 457;
    c.maybeFinishEnterZone();
    generate(903); // previous district
    assert(out.enters == 3);
    generate(904, 457);
    assert(out.enters == 4 && out.lastManager == 904);
    c.resetWorld(); // abrupt loss cannot send exit
    assert(!c.safeZoneManagerId_ && !c.safeZoneEntered_ && !c.safeZoneRetry_);
    session();
    generate(905);
    c.maybeFinishEnterZone();
    c.stop();
    assert(out.enters == 5 && out.exits == 4 && out.disconnects == 2 && out.exitsAtDisconnect == 4);
    puts("SafeZoneManager playgrounds, travel, grabs, retry, disconnect and district switch passed");
}
