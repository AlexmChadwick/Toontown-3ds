// A single update can produce more events than messages. A full pose
// queue must not strand an observer in Sad until the peer jumps again.
#include <cassert>
#include <cstdio>
#include <cstring>
#define private public
#include "net/client.h"
#undef private
#include "net/msg_types.h"

using namespace tt::net;
namespace toon = tt::dc::DistributedToon;
namespace smooth = tt::dc::DistributedSmoothNode;

static void recover(Client& c, uint32_t id, const char* state = "Happy") {
    uint8_t buf[64]{};
    DatagramWriter w(buf, sizeof(buf));
    w.u16(msg::CLIENT_OBJECT_SET_FIELDS);
    w.u32(id);
    w.u16(2);
    w.u16(toon::k_setHp);
    w.i16(1);
    w.u16(toon::k_setAnimState);
    w.string(state);
    w.i16(1000);
    w.i16(c.networkTime(c.now_));
    DatagramReader r(buf, w.size());
    c.handleMessage(r);
    assert(w.ok() && r.ok() && !r.remaining());
}

static void fill(Client& c) {
    for (int i = 0; i < kEventQueue; ++i) c.pushEvent(EventType::Pose, 8000);
}

static void drain(Client& c, int count = kEventQueue) {
    Event e;
    while (count--) assert(c.pollEvent(e) && e.type == EventType::Pose);
}

int main() {
    static Client c;
    c.state_ = State::InZone;
    c.now_ = 12340;
    c.avatarId_ = 123;
    c.numToons_ = kMaxRemoteToons;
    for (int i = 0; i < kMaxRemoteToons; ++i) {
        auto& t = c.toons_[i];
        t.active = true;
        t.doId = 8000 + i;
        t.maxHp = 15;
        t.hp = 0;
        strcpy(t.animState, "Sad");
    }
    Event e;
    // One clear + pose and 254 further poses, then the heal. All 256
    // messages fit one receive tick, but they yield 257 events.
    for (int i = 0; i < kEventQueue - 1; ++i) {
        uint8_t buf[64]{};
        DatagramWriter w(buf, sizeof(buf));
        w.u16(msg::CLIENT_OBJECT_SET_FIELDS);
        w.u32(8000 + i % kMaxRemoteToons);
        w.u16(i ? 1 : 2);
        if (!i) {
            w.u16(smooth::k_clearSmoothing);
            w.i8(0);
        }
        w.u16(smooth::k_setSmPosHpr);
        for (int j = 0; j < 6; ++j) w.i16(i + j);
        w.i16(c.networkTime(c.now_));
        DatagramReader r(buf, w.size());
        c.handleMessage(r);
        assert(w.ok() && r.ok() && !r.remaining());
    }
    recover(c, 8000);
    assert(c.pollEvent(e) && e.type == EventType::ClearSmoothing);
    drain(c, kEventQueue - 1);
    assert(c.pollEvent(e) && e.type == EventType::Anim && e.doId == 8000);
    const auto* healed = c.findToon(e.doId);
    assert(healed && healed->hp == 1 && !strcmp(healed->animState, "Happy"));
    assert(!c.pollEvent(e) && !c.droppedEvents());

    // Multiple changes on every slot, including slots above bit 31.
    // A later unrelated event must stay behind the refreshes at wrap.
    c.evHead_ = c.evTail_ = uint32_t(0) - kEventQueue;
    fill(c);
    for (const auto& t : c.toons_) {
        recover(c, t.doId, "walk");
        recover(c, t.doId);
    }
    drain(c, 1);
    c.pushEvent(EventType::Emote, 8000);
    drain(c, kEventQueue - 1);
    for (const auto& t : c.toons_) {
        assert(c.pollEvent(e) && e.type == EventType::Anim && e.doId == t.doId);
        assert(!strcmp(t.animState, "Happy"));
    }
    assert(c.pollEvent(e) && e.type == EventType::Emote);
    assert(!c.pollEvent(e) && !c.droppedEvents());

    fill(c);
    recover(c, 8000);
    drain(c, 1);
    c.handleLeaving(8000);
    c.toons_[0].active = true;
    c.toons_[0].doId = 9000;
    ++c.numToons_;
    drain(c, kEventQueue - 1);
    assert(c.pollEvent(e) && e.type == EventType::Despawn && e.doId == 8000);
    assert(!c.pollEvent(e));

    for (int i = 1; i < kMaxRemoteToons; ++i) c.toons_[i].active = false;
    for (int reset = 0; reset < 2; ++reset) {
        c.numToons_ = 1;
        c.toons_[0].active = true;
        fill(c);
        recover(c, 9000);
        assert(c.pendingAnims_ == 1);
        drain(c, 2);
        if (reset) c.resetWorld();
        else c.dropZoneObjects();
        drain(c, kEventQueue - 2);
        assert(c.pollEvent(e) && e.type == EventType::Despawn && e.doId == 9000);
        if (reset) assert(c.pollEvent(e) && e.type == EventType::LeftZone);
        assert(!c.pollEvent(e) && !c.droppedEvents());
    }
    puts("PASS healed peer, 48 slots, wrap, emote order, reuse and both resets");
}
