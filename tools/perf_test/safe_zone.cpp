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

    int enters = 0, exits = 0;
    uint32_t lastManager = 0;
    bool reject = false;
    bool sendMessage(const uint8_t* msg, uint32_t len) override {
        DatagramReader r(msg, len);
        if (r.u16() != msg::CLIENT_OBJECT_SET_FIELD) return true;
        const uint32_t id = r.u32();
        const uint16_t field = r.u16();
        if (id == 123) return true; // owner setParent
        assert(id && r.ok() && !r.remaining());
        if (reject) return false;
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
    travel(2521); // playground interior
    travel(2000);
    assert(out.enters == 1 && !out.exits);
    travel(2226);
    assert(out.exits == 1);
    assert(c.changeStreetCell(2225, nullptr, 0));
    travel(2605); // street interior
    travel(11000); // Cog HQ courtyard
    travel(10500); // facility
    travel(62000); // dynamic zone with apparent playground suffix
    travel(20000); // tutorial
    assert(out.enters == 1 && out.exits == 1);
    travel(1000);
    assert(out.enters == 2 && out.lastManager == 901);
    c.handleLeaving(901);
    travel(2100);
    travel(2000);
    generate(902, 457);
    generate(902, 456, 2000);
    assert(out.enters == 2 && out.exits == 1);
    generate(902); // late replacement
    assert(out.enters == 3 && out.lastManager == 902);
    c.handleLeaving(901); // stale removal
    travel(2301);
    assert(out.exits == 2 && out.lastManager == 902);

    session(); // no stale manager on reconnect
    c.maybeFinishEnterZone();
    assert(c.inZone() && out.enters == 3);
    out.reject = true;
    generate(903);
    assert(out.enters == 3);
    out.reject = false;
    c.update(31000);
    c.update(32000);
    assert(out.enters == 4 && out.lastManager == 903);
    travel(22000); // Welcome Valley copy of TTC
    travel(22226);
    assert(out.enters == 4 && out.exits == 3);
    travel(17000); // golf playground
    assert(out.enters == 5);
    // On a trolley instance the game and purchase manager may overlap.
    // Losing the last one ends healing even before leaving this zone.
    travel(62000);
    assert(out.exits == 4);
    uint8_t empty[1] = {};
    DatagramReader fields(empty, 0);
    auto game = [&] {
        assert(c.handleMinigameEnter(910, tt::dc::DistributedCatchGame::kClassId, fields, nullptr, 0, false));
    };
    auto shop = [&] {
        uint8_t players[4 * kMinigamePlayers] = {};
        DatagramWriter w(players, sizeof(players));
        w.u32(c.avatarId());
        DatagramReader roster(players, sizeof(players));
        constexpr uint16_t ids = tt::dc::PurchaseManager::k_setPlayerIds;
        assert(c.handlePurchaseEnter(911, tt::dc::PurchaseManager::kClassId, roster, &ids, 1, false));
    };
    game();
    shop();
    c.handleLeaving(910);
    assert(out.enters == 6 && out.exits == 4);
    c.handleLeaving(911);
    assert(out.exits == 5);
    game();
    c.handleLeaving(910);
    assert(out.enters == 7 && out.exits == 6);
    shop();
    c.handleLeaving(911);
    assert(out.enters == 8 && out.exits == 7);
    puts("SafeZoneManager: district, loader transitions, absence, replacement, retry and reconnect checked");
}
