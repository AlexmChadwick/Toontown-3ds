#include <cassert>
#include <cstdio>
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
    bool sendMessage(const uint8_t* bytes, uint32_t len) override {
        DatagramReader r(bytes, len);
        assert(r.u16() == msg::CLIENT_ADD_INTEREST_MULTIPLE);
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
    // 2200.tz: the cell named by TTC's tunnel plus visible neighbours.
    const uint16_t pvs[] = {2200, 2222, 2223, 2224, 2225, 2226, 2233, 2234, 2235};
    assert(c.changeStreetCell(2226, pvs, 9));
    assert(c.changeStreetCell(2226, pvs, 9));
    assert(capture.sends == 1 && c.numVisZones_ == 9);
    c.sendPlaceInterest(c.zoneId());
    assert(capture.sends == 2);
}
