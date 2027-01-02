// Decode real remote toon messages in memory, without a socket.
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#define private public
#include "net/client.h"
#undef private
#include "net/connection.h"
#include "net/msg_types.h"

using namespace tt::net;
namespace smooth = tt::dc::DistributedSmoothNode;
constexpr uint32_t remoteId = 456;

static void fieldBoundaries(Client& c) {
    // Stored components and live poses may be followed immediately by
    // another field. Consume exactly the DC layout or keep the old sample.
    uint8_t input[32]{};
    RemoteToon before{};
    before.x = before.y = before.z = 5;
    before.h = before.p = before.r = 15;
    before.sampleMs = before.lastUpdateTick = 50;
    before.hp = 42;
    before.maxHp = 50;
    before.parentToken = kParentDonaldsBoat;
    before.active = true;
    for (uint16_t id = tt::dc::DistributedNode::k_setX; id <= smooth::k_setSmPosHprL; ++id) {
        const auto* desc = findField(id);
        assert(desc && desc->fixedSize && desc->fixedSize < sizeof(input));
        RemoteToon t = before;
        DatagramReader partial(input, desc->fixedSize - 1);
        assert(!c.applyToonField(t, partial, id) && !partial.ok());
        assert(t.x == 5 && t.y == 5 && t.z == 5 && t.h == 15 && t.p == 15 && t.r == 15);
        assert(t.sampleMs == 50 && t.lastUpdateTick == 50 && !t.moving);
        t.active = false;
        DatagramReader full(input, sizeof(input));
        assert(c.applyToonField(t, full, id) && full.ok() && full.pos() == desc->fixedSize);
        assert(t.lastUpdateTick == c.now_);
    }
    for (uint16_t id : {tt::dc::DistributedToon::k_setHp, tt::dc::DistributedToon::k_setMaxHp}) {
        DatagramReader partial(input, 1);
        assert(!c.applyToonField(before, partial, id) && !partial.ok());
        assert(before.hp == 42 && before.maxHp == 50);
    }
    DatagramReader parent(input, 3);
    assert(!c.applyToonField(before, parent, tt::dc::DistributedNode::k_setParent) && !parent.ok());
    assert(before.parentToken == kParentDonaldsBoat);
    Event ev;
    assert(!c.pollEvent(ev));
}

// Replay one full visibility pool through the real message dispatcher. Build
// with -DTT_POSE_BENCH to time a longer run without the transport or renderer.
static void crowd() {
    static Client c;
    c.timeSynced_ = true;
    c.now_ = 144550;
    c.numToons_ = kMaxRemoteToons;
    uint8_t input[kMaxRemoteToons][32]{};
    uint32_t lengths[kMaxRemoteToons]{};
    const uint16_t fields[] = {smooth::k_setSmXYH, smooth::k_setSmH, smooth::k_setSmXYZH,
                               smooth::k_setSmPosHpr, smooth::k_setSmStop, smooth::k_setComponentT};
    for (int i = 0; i < kMaxRemoteToons; ++i) {
        auto& t = c.toons_[i];
        t.active = true;
        t.doId = 8000 + i;
        const auto field = fields[i % 6];
        DatagramWriter w(input[i], sizeof(input[i]));
        w.u16(msg::CLIENT_OBJECT_SET_FIELD);
        w.u32(t.doId);
        w.u16(field);
        const auto* desc = findField(field);
        assert(desc && desc->fixedSize >= 2 && desc->fixedSize < 24);
        for (int j = 2; j < desc->fixedSize; j += 2) w.i16(int16_t((i + 1) * 10));
        w.i16(c.networkTime(c.now_ - 30));
        assert(w.ok());
        lengths[i] = w.size();
    }
#ifdef TT_POSE_BENCH
    constexpr int repeats = 20000;
#else
    constexpr int repeats = 2;
#endif
    const auto start = std::chrono::steady_clock::now();
    for (int pass = 0; pass < repeats; ++pass) {
        for (int i = 0; i < kMaxRemoteToons; ++i) {
            DatagramReader reader(input[i], lengths[i]);
            c.handleMessage(reader);
            assert(reader.ok() && !reader.remaining());
        }
        Event event;
        for (int i = 0; i < kMaxRemoteToons; ++i) {
            const auto& t = c.toons_[i];
            assert(t.sampleMs == (i % 6 == 5 ? c.now_ : c.now_ - 30));
            if (i % 6 == 4) continue; // no movement before stop
            if (i % 6 == 5) {
                assert(c.pollEvent(event) && event.type == EventType::ClearSmoothing && event.doId == t.doId);
            } else {
                assert(t.h == i + 1);
            }
            assert(c.pollEvent(event) && event.type == EventType::Pose && event.doId == t.doId);
        }
        assert(!c.pollEvent(event) && !c.droppedEvents());
    }
    const auto elapsed = std::chrono::steady_clock::now() - start;
    if (repeats > 2) std::printf("crowd replay %.2f ns/message\n",
        std::chrono::duration<double, std::nano>(elapsed).count() / (repeats * kMaxRemoteToons));

    // While the pool is full a kart can still send the same pose fields.
    auto& vehicle = c.racingVehicles_[0];
    vehicle.active = true;
    vehicle.doId = 9000;
    DatagramWriter kart(input[0], sizeof(input[0]));
    kart.u16(msg::CLIENT_OBJECT_SET_FIELD);
    kart.u32(vehicle.doId);
    kart.u16(smooth::k_setSmH);
    kart.i16(1230);
    kart.i16(c.networkTime(c.now_ - 20));
    DatagramReader message(input[0], kart.size());
    c.handleMessage(message);
    assert(message.ok() && !message.remaining() && vehicle.h == 123 && vehicle.poseMs == c.now_ - 20);
    Event ev;
    assert(c.pollEvent(ev) && ev.type == EventType::RacingVehicleState && ev.doId == vehicle.doId);
    assert(!c.pollEvent(ev));

    // A peer can change animation, Laff and reference frame in one tick.
    // The same field IDs on the local avatar still update the owner view.
    c.avatarId_ = 10000;
    auto& last = c.toons_[kMaxRemoteToons - 1];
    uint8_t buffer[96]{};
    DatagramWriter state(buffer, sizeof(buffer));
    state.u16(msg::CLIENT_OBJECT_SET_FIELDS);
    state.u32(last.doId);
    state.u16(4);
    state.u16(tt::dc::DistributedNode::k_setParent);
    state.u32(kParentDonaldsBoat);
    state.u16(tt::dc::DistributedToon::k_setMaxHp);
    state.i16(50);
    state.u16(tt::dc::DistributedToon::k_setHp);
    state.i16(42);
    state.u16(tt::dc::DistributedToon::k_setAnimState);
    state.string("Happy");
    state.i16(1000);
    state.i16(c.networkTime(c.now_));
    DatagramReader remote(buffer, state.size());
    c.handleMessage(remote);
    assert(remote.ok() && !remote.remaining() && last.parentToken == kParentDonaldsBoat);
    assert(last.hp == 42 && last.maxHp == 50 && !strcmp(last.animState, "Happy") && last.animRate == 1);
    assert(c.pollEvent(ev) && ev.type == EventType::Anim && ev.doId == last.doId);
    assert(!c.pollEvent(ev));
    DatagramWriter hp(buffer, sizeof(buffer));
    hp.u16(msg::CLIENT_OBJECT_SET_FIELD);
    hp.u32(c.avatarId_);
    hp.u16(tt::dc::DistributedToon::k_setHp);
    hp.i16(18);
    DatagramReader owner(buffer, hp.size());
    c.handleMessage(owner);
    assert(owner.ok() && !owner.remaining() && c.ownStats().hp == 18 && last.hp == 42);
    assert(c.pollEvent(ev) && ev.type == EventType::Stats && ev.doId == c.avatarId_);
    assert(!c.pollEvent(ev));
}

// Transport closed with a final batch of poses waiting in the receive ring.
struct Closed : Transport {
    bool read = false;
    void connect(const char*, uint16_t) override {}
    void disconnect() override {}
    Status status() const override { return Status::Disconnected; }
    uint32_t session() const override { return 1; }
    const char* lastError() const override { return ""; }
    bool sendMessage(const uint8_t*, uint32_t) override { return false; }
    void setHeartbeat(bool) override {}
    int recvMessage(uint8_t* bytes, uint32_t cap) override {
        if (read) return 0;
        read = true;
        DatagramWriter w(bytes, cap);
        w.u16(msg::CLIENT_OBJECT_SET_FIELDS);
        w.u32(remoteId);
        w.u16(kEventQueue - 1);
        for (int i = 1; i < kEventQueue; ++i) {
            w.u16(smooth::k_setSmH);
            w.i16(i);
            w.i16(i);
        }
        assert(w.ok());
        return w.size();
    }
};

int main() {
    crowd();
    static Client c;
    c.now_ = 655360;
    c.timeSynced_ = true;
    fieldBoundaries(c);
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
    assert(!incomplete.ok() && toon->moving && !c.pollEvent(ev));

    // A timestamp-only stop after clear has no new coordinates to snap to.
    auto stop = [&](bool clear) {
        DatagramWriter w(bytes, sizeof(bytes));
        w.u16(msg::CLIENT_OBJECT_SET_FIELDS);
        w.u32(remoteId);
        w.u16(clear ? 2 : 1);
        if (clear) {
            w.u16(smooth::k_clearSmoothing);
            w.i8(0);
        }
        w.u16(smooth::k_setSmStop);
        w.i16(c.networkTime(c.now_));
        DatagramReader r(bytes, w.size());
        c.handleMessage(r);
        assert(r.ok() && !r.remaining() && !toon->moving);
    };
    stop(true);
    assert(c.pollEvent(ev) && ev.type == EventType::ClearSmoothing && ev.doId == remoteId);
    assert(!c.pollEvent(ev));

    // The next partial pose retains the last coordinates and resumes movement.
    c.now_ += 100;
    DatagramWriter heading(bytes, sizeof(bytes));
    heading.u16(msg::CLIENT_OBJECT_SET_FIELD);
    heading.u32(remoteId);
    heading.u16(smooth::k_setSmH);
    heading.i16(400);
    heading.i16(c.networkTime(c.now_));
    DatagramReader turn(bytes, heading.size());
    c.handleMessage(turn);
    assert(turn.ok() && !turn.remaining() && toon->moving);
    assert(toon->x == 1 && toon->y == -2 && toon->h == 40 && toon->sampleMs == c.now_);
    assert(c.pollEvent(ev) && ev.type == EventType::Pose && ev.doId == remoteId);
    assert(!c.pollEvent(ev));

    stop(false);
    assert(c.pollEvent(ev) && ev.type == EventType::Pose && ev.doId == remoteId);
    stop(false);
    assert(!c.pollEvent(ev));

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

    // A peer might not emote again for many minutes. A 16-bit centisecond
    // stamp can appear to go backwards, or match the previous one exactly.
    auto emote = [&](int id, int16_t stamp, bool accepted) {
        const auto serial = toon->emoteSerial;
        DatagramWriter w(bytes, sizeof(bytes));
        w.u16(msg::CLIENT_OBJECT_SET_FIELD);
        w.u32(remoteId);
        w.u16(tt::dc::DistributedToon::k_setEmoteState);
        w.i16(id);
        w.i16(1000);
        w.i16(stamp);
        DatagramReader message(bytes, w.size());
        c.handleMessage(message);
        assert(message.ok() && !message.remaining());
        assert(toon->emoteSerial == serial + accepted);
        if (accepted) {
            assert(toon->emoteId == id && toon->emoteStamp == stamp);
            assert(c.pollEvent(ev) && ev.type == EventType::Emote && ev.doId == remoteId);
        }
        assert(!c.pollEvent(ev));
    };
    c.now_ = 655360 + 327670; // final positive tick before signed wrap
    emote(2, c.networkTime(c.now_), true);
    c.now_ += 10;
    emote(3, c.networkTime(c.now_), true); // short gap over a signed boundary
    emote(3, c.networkTime(c.now_), false);
    emote(4, c.networkTime(c.now_ - 20), false);
    emote(-1, c.networkTime(c.now_), false);
    c.now_ += 327680;
    emote(4, c.networkTime(c.now_), true);
    c.now_ += 400000;
    emote(2, c.networkTime(c.now_ - 30), true);
    assert(toon->emoteMs == c.now_ - 30);
    c.now_ += 655360;
    emote(2, c.networkTime(c.now_ - 30), true);
    emote(2, c.networkTime(c.now_ - 30), false);
    c.timeSynced_ = false;
    c.now_ += 400000;
    emote(4, c.networkTime(c.now_ - 30), true);
    assert(toon->emoteMs == c.now_);
    c.timeSynced_ = true;

    Closed closed;
    static uint8_t rx[65536];
    c.rx_ = rx;
    c.transport_ = &closed;
    c.state_ = State::InZone;
    c.session_ = closed.session();
    c.evTail_ = c.evHead_ = uint32_t(0) - kEventQueue; // cross counter wrap
    c.pushEventArg(EventType::TwoDToonAction, remoteId, 7);
    c.update(c.now_ + 100);
    assert(c.state() == State::Backoff && !c.numRemoteToons());
    assert(c.pollEvent(ev) && ev.type == EventType::TwoDToonAction && ev.arg == 7);
    c.pushEvent(EventType::Spawn, 789); // re-use the just-freed slot
    for (int i = 1; i < kEventQueue; ++i)
        assert(c.pollEvent(ev) && ev.type == EventType::Pose && ev.doId == remoteId);
    assert(c.pollEvent(ev) && ev.type == EventType::LeftZone && !ev.doId);
    assert(c.pollEvent(ev) && ev.type == EventType::Spawn && ev.doId == 789);
    assert(!c.pollEvent(ev) && c.droppedEvents() == 1); // only the per-toon Despawn

    // An unsaturated reset keeps the normal per-object cleanup order.
    c.state_ = State::InZone;
    c.toons_[0].active = true;
    c.numToons_ = 1;
    c.resetWorld();
    assert(c.pollEvent(ev) && ev.type == EventType::Despawn && ev.doId == remoteId);
    assert(c.pollEvent(ev) && ev.type == EventType::LeftZone);
    assert(!c.pollEvent(ev));

    // A quiet reconnect can leave the ring empty exactly at the boundary.
    c.state_ = State::InZone;
    for (int i = 0; i < kEventQueue; ++i) c.pushEvent(EventType::Pose, remoteId);
    c.resetWorld();
    for (int i = 0; i < kEventQueue; ++i)
        assert(c.pollEvent(ev) && ev.type == EventType::Pose);
    assert(c.pollEvent(ev) && ev.type == EventType::LeftZone);
    assert(!c.pollEvent(ev) && c.droppedEvents() == 1);
}
