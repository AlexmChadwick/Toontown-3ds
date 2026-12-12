// Real client, in-memory transport. Stock servers eject unknown global sends.
#include <cassert>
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
        assert(r.u16() == msg::CLIENT_OBJECT_SET_FIELD);
        assert(r.u32() == 4721);
        assert(r.u16() == tt::dc::TTPlatformManager::k_setMyPlatform);
        assert(r.u8() == kPlatformN3ds);
        assert(r.ok() && !r.remaining());
        ++sends;
        return true;
    }
};

int main() {
    static Client c;
    Capture capture;
    c.transport_ = &capture;
    c.avatarId_ = 123;
    c.state_ = State::InZone;
    c.platformUpdate();
    assert(capture.sends == 0);
    c.cfg_.badges = true;
    c.platformUpdate();
    c.platformUpdate();
    assert(capture.sends == 1);
    c.platformHandleEject(117, "Unknown object 4721");
    c.platformReset();
    c.platformUpdate();
    assert(capture.sends == 1);
}
