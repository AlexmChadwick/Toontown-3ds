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
        if (sends == 0) {
            assert(r.u32() == 4721);
            assert(r.u16() == tt::dc::TTPlatformManager::k_setMyPlatform);
            assert(r.u8() == kPlatformN3ds);
        } else {
            const uint16_t fields[] = {tt::groups::kSetContext, tt::groups::kRequestBoard, tt::groups::kStopBoard};
            assert(sends <= 3 && r.u32() == 4722);
            assert(r.u16() == fields[sends - 1]);
            if (sends == 1) {
                assert(r.u32() == 2000 && r.u32() == 321);
                assert(r.u8() == tt::groups::activityFor(2000));
                assert(r.u16() == 0);
            }
        }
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
    c.groupsWatch(true);
    assert(capture.sends == 0);
    c.cfg_.badges = true;
    c.platformUpdate();
    c.platformUpdate();
    assert(capture.sends == 1);
    c.platformHandleEject(117, "Unknown object 4721");
    c.platformReset();
    c.platformUpdate();
    assert(capture.sends == 1);
    c.cfg_.groups = true;
    c.cfg_.zoneId = 2000;
    c.shardId_ = 321;
    c.groupsWatch(true);
    c.groupsWatch(true);
    assert(capture.sends == 3);
    c.groupsWatch(false);
    c.groupsWatch(false);
    assert(capture.sends == 4);

    c.friends_.teleport = {true, 456, 1, 321, 1000, 1105, 0};
    auto pending = [&]() {
        c.groups_.awaitFriend = 456;
        c.groups_.hoodFallback = 1000;
    };
    uint32_t zone = 0;
    bool fromMap = false;
    pending();
    c.groupsResult(tt::groups::kOpLeave, tt::groups::kErrRate, 77);
    c.groupsOnTeleportResult();
    assert(c.groupsTakeTravel(zone, fromMap) && zone == 1105 && !fromMap);
    pending();
    c.groupsResult(tt::groups::kOpLeave, tt::groups::kOk, 77);
    c.groupsOnTeleportResult();
    assert(!c.groupsTakeTravel(zone, fromMap) && !c.groups_.hoodFallback);
    c.groups_.goZone = 1000;
    c.groups_.goFromMap = true;
    c.groupsResult(tt::groups::kOpLeave, tt::groups::kOk, 77);
    assert(!c.groupsTakeTravel(zone, fromMap) && !c.groups_.goFromMap);
    pending();
    c.groupsCancelTravel();
    c.groupsOnTeleportResult();
    assert(!c.groupsTakeTravel(zone, fromMap));
}
