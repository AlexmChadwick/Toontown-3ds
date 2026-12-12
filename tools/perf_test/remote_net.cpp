// Decode real remote toon messages in memory, without a socket.
#include <cassert>
#define private public
#include "net/client.h"
#undef private
#include "net/msg_types.h"

using namespace tt::net;
namespace smooth = tt::dc::DistributedSmoothNode;
constexpr uint32_t remoteId = 456;

int main() {
    static Client c;
    c.now_ = 655360;
    c.timeSynced_ = true;
    uint8_t bytes[8192] = {}, blank[1024] = {};
    DatagramWriter enter(bytes, sizeof(bytes));
    enter.u16(msg::CLIENT_ENTER_OBJECT_REQUIRED_OTHER);
    enter.u32(remoteId);
    enter.u32(123);
    enter.u32(2226);
    const auto& cls = *findClass(tt::dc::DistributedToon::kClassId);
    enter.u16(cls.classId);
    for (int i = 0; i < cls.otherCount; ++i) {
        DatagramReader field(blank, sizeof(blank));
        assert(skipField(field, requiredOther(cls)[i]));
        enter.bytes(blank, field.pos());
    }
    // A stored timestamp 400 s old decodes 255.36 s ahead on the live clock.
    const int16_t old = c.networkTime(c.now_ - 400000);
    assert(c.networkToLocal(old, c.now_) == c.now_ + 255360);
    enter.u16(1);
    enter.u16(smooth::k_setComponentT);
    enter.i16(old);
    DatagramReader spawn(bytes, enter.size());
    c.handleMessage(spawn);
    assert(spawn.ok() && !spawn.remaining());
    const auto* toon = c.toonById(remoteId);
    assert(toon && toon->sampleMs == c.now_);
    Event ev;
    assert(c.pollEvent(ev) && ev.type == EventType::Spawn && ev.doId == remoteId);
    assert(!c.pollEvent(ev));

    // A reset and live pose may arrive together. Preserve both field order
    // and the live timestamp even when the sender is behind the local clock.
    c.now_ += 100;
    DatagramWriter update(bytes, sizeof(bytes));
    update.u16(msg::CLIENT_OBJECT_SET_FIELDS);
    update.u32(remoteId);
    update.u16(2);
    update.u16(smooth::k_clearSmoothing);
    const auto truncated = update.size();
    update.i8(0);
    update.u16(smooth::k_setSmXYH);
    update.i16(10);
    update.i16(-20);
    update.i16(300);
    update.i16(c.networkTime(c.now_ - 30));
    DatagramReader live(bytes, update.size());
    c.handleMessage(live);
    assert(live.ok() && !live.remaining());
    assert(c.pollEvent(ev) && ev.type == EventType::ClearSmoothing && ev.doId == remoteId);
    assert(c.pollEvent(ev) && ev.type == EventType::Pose && ev.doId == remoteId);
    assert(!c.pollEvent(ev));
    assert(toon->sampleMs == c.now_ - 30 && toon->x == 1 && toon->y == -2 && toon->h == 30);

    DatagramReader incomplete(bytes, truncated);
    c.handleMessage(incomplete);
    assert(!incomplete.ok() && !c.pollEvent(ev));

    DatagramWriter stored(bytes, sizeof(bytes));
    stored.u16(msg::CLIENT_OBJECT_SET_FIELD);
    stored.u32(remoteId);
    stored.u16(smooth::k_setComponentT);
    stored.i16(old);
    DatagramReader snapshot(bytes, stored.size());
    c.handleMessage(snapshot);
    assert(snapshot.ok() && !snapshot.remaining() && toon->sampleMs == c.now_);
    assert(c.pollEvent(ev) && ev.type == EventType::ClearSmoothing && ev.doId == remoteId);
    assert(c.pollEvent(ev) && ev.type == EventType::Pose && ev.doId == remoteId);
    assert(!c.pollEvent(ev));
}
