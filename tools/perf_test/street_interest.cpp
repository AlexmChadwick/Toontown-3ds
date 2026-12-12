#include <cassert>
#include <cstdio>
#include <cstring>
#define private public
#include "net/client.h"
#undef private
#include "net/connection.h"
#include "net/msg_types.h"

using namespace tt::net;

struct Capture : Transport {
    void connect(const char*, uint16_t) override {}
    void disconnect() override {}
    Status status() const override { return Status::Connected; }
    uint32_t session() const override { return 1; }
    const char* lastError() const override { return ""; }
    int recvMessage(uint8_t*, uint32_t) override { return 0; }
    void setHeartbeat(bool) override {}
    int sends = 0;
    int animations = 0;
    bool sendMessage(const uint8_t* bytes, uint32_t len) override {
        DatagramReader r(bytes, len);
        const auto type = r.u16();
        if (type == msg::CLIENT_OBJECT_SET_FIELD) {
            assert(r.u32() == 456 && r.u16() == tt::dc::DistributedToon::k_setAnimState);
            char name[32];
            r.string(name, sizeof(name));
            assert(!strcmp(name, animations % 2 ? "TeleportIn" : "TeleportOut"));
            assert(r.i16() == 1000);
            r.i16(); // network time
            assert(r.ok() && !r.remaining());
            ++animations;
            return true;
        }
        assert(type == msg::CLIENT_ADD_INTEREST_MULTIPLE);
        r.u32();
        r.u16();
        assert(r.u32() == 123);
        const unsigned expected[] = {2200, 2226, 2222, 2223, 2224, 2225, 2233, 2234, 2235};
        assert(r.u16() == 9);
        for (auto z : expected) assert(r.u32() == z);
        assert(r.ok() && !r.remaining());
        ++sends;
        return true;
    }
};

int main() {
    static Client c;
    Capture capture;
    c.transport_ = &capture;
    c.cfg_.zoneId = 2226;
    c.shardId_ = 123;
    c.state_ = State::InZone;
    // On the first covered frame the street is still subscribed. Teleport has
    // no animation name between departure and arrival, even while in zone.
    c.avatarId_ = 456;
    assert(c.sendAnimState("TeleportOut", 1.0f));
    assert(!c.sendAnimState(nullptr, 1.0f));
    assert(capture.animations == 1);
    assert(c.sendAnimState("TeleportIn", 1.0f));
    assert(capture.animations == 2);
    c.avatarId_ = 0;
    // 2200.tz: the cell named by TTC's tunnel plus visible neighbours.
    const uint16_t pvs[] = {2200, 2222, 2223, 2224, 2225, 2226, 2233, 2234, 2235};
    assert(c.changeStreetCell(2226, pvs, 9));
    assert(c.changeStreetCell(2226, pvs, 9));
    assert(capture.sends == 1 && c.numVisZones_ == 9);
    c.sendPlaceInterest(c.zoneId());
    assert(capture.sends == 2);

    // The branch is always requested even when the visibility list omits it.
    assert(c.changeStreetCell(2226, pvs + 1, 8));
    assert(capture.sends == 3 && c.numVisZones_ == 8);
    auto addToon = [&] {
        auto& t = c.toons_[0];
        t.active = true;
        t.doId = 456;
        t.zoneId = c.zoneId();
        t.parentId = c.shardId_;
        c.numToons_ = 1;
    };
    auto move = [&](uint32_t parent, uint32_t zone) {
        uint8_t bytes[14];
        DatagramWriter w(bytes, sizeof(bytes));
        w.u16(msg::CLIENT_OBJECT_LOCATION);
        w.u32(456);
        w.u32(parent);
        w.u32(zone);
        DatagramReader r(bytes, w.size());
        c.handleMessage(r);
        assert(r.ok() && !r.remaining());
        const auto* t = c.toonById(456);
        return t && t->zoneId == zone && t->parentId == parent;
    };
    addToon();
    assert(move(123, 2200));
    assert(move(123, 2223));
    assert(!move(123, 2300) && !c.numToons_);
    addToon();
    assert(!move(124, 2200) && !c.numToons_);
    c.cfg_.zoneId = 2742;
    c.numVisZones_ = 0;
    addToon();
    assert(!move(123, 2700) && !c.numToons_);
}
