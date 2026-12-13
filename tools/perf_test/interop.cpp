// Exercise the gameplay client and actual wire format without a live server.
#include <cassert>
#include <cstdio>
#include <initializer_list>
#define private public
#include "net/client.h"
#undef private
#include "net/connection.h"
#include "net/msg_types.h"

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
    bool sendMessage(const uint8_t* msg, uint32_t size) override {
        if (reject) return false;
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

int main() {
    static Client c;
    Wire wire;
    travel(c, wire);
    puts("Gameplay interop checks passed");
}
