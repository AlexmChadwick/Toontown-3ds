// Exercise the real management generate and place-interest paths without a server.
#include <cassert>
#include <initializer_list>
#include <cstdio>
#include <cstdlib>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#define private public
#include "net/client.h"
#undef private
#include "net/connection.h"
#include "net/msg_types.h"

using namespace tt::net;
namespace toon = tt::dc::DistributedToon;
namespace manager = tt::dc::SafeZoneManager;

struct Capture : Transport {
    void connect(const char*, uint16_t) override {}
    void disconnect() override {}
    Status link = Status::Connected;
    Status status() const override { return link; }
    uint32_t generation = 1;
    uint32_t session() const override { return generation; }
    const char* lastError() const override { return ""; }

    struct Field { uint16_t id; int16_t value; };
    const Field* next = nullptr;
    size_t remaining = 0;
    int recvMessage(uint8_t* bytes, uint32_t capacity) override {
        if (!remaining) return 0;
        DatagramWriter w(bytes, capacity);
        w.u16(msg::CLIENT_OBJECT_SET_FIELD);
        w.u32(123);
        w.u16(next->id);
        w.i16(next->value);
        assert(w.ok());
        ++next;
        --remaining;
        return w.size();
    }
    void setHeartbeat(bool) override {}

    int enters = 0, exits = 0, grabs = 0, disconnects = 0, exitsAtDisconnect = 0;
    uint32_t lastManager = 0;
    bool reject = false;
    uint32_t space = UINT32_MAX;
    int locations = 0, interests = 0, hellos = 0;
    uint32_t location = 0, interest = 0;
    int rejectExit = 0, rejectDisconnect = 0;
    bool sendMessage(const uint8_t* msg, uint32_t len) override {
        DatagramReader r(msg, len);
        const auto type = r.u16();
        assert(link == Status::Connected);
        if (reject || space < len + 2) return false;
        space -= len + 2;
        if (type == msg::CLIENT_HELLO) ++hellos;
        if (type == msg::CLIENT_OBJECT_LOCATION) {
            ++locations;
            r.u32();
            r.u32();
            location = r.u32();
        }
        if (type == msg::CLIENT_ADD_INTEREST) {
            ++interests;
            r.u32();
            assert(r.u16() == 3 && r.u32() == 456);
            interest = r.u32();
        }
        if (type == msg::CLIENT_DISCONNECT) {
            assert(!rejectExit);
            if (rejectDisconnect) {
                --rejectDisconnect;
                return false;
            }
            ++disconnects;
            exitsAtDisconnect = exits;
        }
        if (type != msg::CLIENT_OBJECT_SET_FIELD) return true;
        const uint32_t id = r.u32();
        const uint16_t field = r.u16();
        if (id == 123 || id == 124) return true; // owner setParent
        assert(id && r.ok() && !r.remaining());
        if (field == tt::dc::DistributedTreasure::k_requestGrab) {
            assert(id == 777);
            ++grabs;
            return true;
        }
        lastManager = id;
        if (field == manager::k_enterSafeZone) ++enters;
        else {
            assert(field == manager::k_exitSafeZone);
            if (rejectExit) {
                --rejectExit;
                return false;
            }
            ++exits;
        }
        return true;
    }
};

static int connectPeer(Connection& conn) {
    int listener = socket(AF_INET, SOCK_STREAM, 0);
    assert(listener >= 0);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t size = sizeof(addr);
    assert(bind(listener, reinterpret_cast<sockaddr*>(&addr), size) == 0);
    assert(getsockname(listener, reinterpret_cast<sockaddr*>(&addr), &size) == 0);
    assert(listen(listener, 1) == 0);
    assert(conn.init());
    conn.connect("127.0.0.1", ntohs(addr.sin_port));
    const uint32_t start = plat::nowMs();
    while (conn.status() != Transport::Status::Connected) {
        assert(plat::nowMs() - start < 3000);
        plat::sleepMs(1);
    }
    int peer = accept(listener, nullptr, nullptr);
    assert(peer >= 0);
    close(listener);
    timeval timeout{3, 0};
    assert(setsockopt(peer, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) == 0);
    return peer;
}
// Pair the real receive ring with a peer using SafeZoneManagerAI's rule.
// A full Toon gets no job. Each accepted injured enter restarts the clock.
static void checkRewards(Client& c) {
    Connection conn;
    int peer = connectPeer(conn);
    c.transport_ = &conn;
    c.session_ = conn.session();
    uint8_t bytes[4096];
    DatagramWriter w(bytes, sizeof(bytes));
    auto field = [&](uint16_t id, int hp) {
        w.u16(10);
        w.u16(msg::CLIENT_OBJECT_SET_FIELD);
        w.u32(123);
        w.u16(id);
        w.i16(hp);
    };
    int serverHp = 42, serverMax = 43, enters = 0;
    uint32_t managerId = 901;
    uint32_t due = 0;
    auto step = [&](uint32_t ms, uint32_t offset, uint32_t count, uint32_t queued) {
        if (count) assert(send(peer, bytes + offset, count, 0) == ssize_t(count));
        const uint32_t start = plat::nowMs();
        for (;;) {
            {
                plat::LockGuard lock(conn.recvLock_);
                if (conn.recv_.used() == queued) break;
            }
            assert(plat::nowMs() - start < 3000);
            plat::sleepMs(1);
        }
        const auto before = c.msgsOut_;
        c.update(ms);
        assert(c.inZone());
        for (auto i = before; i != c.msgsOut_; ++i) {
            uint8_t reply[10];
            assert(recv(peer, reply, sizeof(reply), MSG_WAITALL) == sizeof(reply));
            DatagramReader r(reply, sizeof(reply));
            assert(r.u16() == 8 && r.u16() == msg::CLIENT_OBJECT_SET_FIELD);
            assert(r.u32() == managerId && r.u16() == manager::k_enterSafeZone);
            ++enters;
            if (serverHp < serverMax) due = ms + 30000;
        }
    };
    auto deliver = [&](uint32_t ms) { step(ms, 0, w.size(), w.size()); };
    auto leaveForStreet = [&] {
        assert(c.changeZone(2200));
        uint8_t exit[10];
        assert(recv(peer, exit, sizeof(exit), MSG_WAITALL) == sizeof(exit));
        DatagramReader r(exit, sizeof(exit));
        assert(r.u16() == 8 && r.u16() == msg::CLIENT_OBJECT_SET_FIELD);
        assert(r.u32() == managerId && r.u16() == manager::k_exitSafeZone);
        due = 0;
        for (uint32_t zone : {1, 2200}) {
            uint8_t travel[16 + 18];
            assert(recv(peer, travel, sizeof(travel), MSG_WAITALL) == sizeof(travel));
            DatagramReader t(travel, sizeof(travel));
            assert(t.u16() == 14 && t.u16() == msg::CLIENT_OBJECT_LOCATION);
            assert(t.u32() == 123 && t.u32() == 456 && t.u32() == zone);
            assert(t.u16() == 16 && t.u16() == msg::CLIENT_ADD_INTEREST);
            const auto context = t.u32();
            assert(t.u16() == 3 && t.u32() == 456 && t.u32() == zone);
            c.handleInterestDone(context, 3);
        }
        assert(c.inZone() && c.zoneId() == 2200);
        w.reset();
        field(toon::k_setHp, serverHp);
        deliver(c.now_ + 100);
        step(60350, 0, 0, 0);
        assert(!due && enters == 1 && c.ownStats().hp == serverHp);
    };
    enum Mode { Split, PumpLimit, Delayed, ExistingJob, Damage, Replacement, InTransit, SecondReward };
    auto run = [&](int hp, Mode mode, uint32_t split = 12) {
        c.resetWorld();
        c.avatarId_ = 123;
        c.cfg_.zoneId = 2000;
        c.state_ = State::InZone;
        c.shardId_ = 456;
        c.safeZoneManagerId_ = managerId = 901;
        serverMax = 43;
        c.ownStats_.hp = c.ownStats_.maxHp = 42;
        due = enters = 0;
        const bool active = mode == ExistingJob;
        if (active) {
            w.reset();
            field(toon::k_setHp, serverHp = 41);
            deliver(1);
            assert(due == 30001);
            w.reset();
            field(toon::k_setHp, serverHp = 42);
            deliver(50);
        }
        serverHp = 43;
        w.reset();
        if (mode == PumpLimit)
            for (int i = 0; i < 255; ++i) field(toon::k_setHp, 42);
        if (mode == Damage) field(toon::k_setHp, 41);
        const auto prefix = w.size();
        field(toon::k_setMaxHp, 43);
        field(toon::k_toonUp, 43);
        field(toon::k_setHp, 43);
        const uint32_t first = mode == PumpLimit ? w.size() : prefix + split;
        step(100, 0, first, first);
        assert(c.ownStats().hp == (mode == Damage ? 41 : 42) && c.ownStats().maxHp == 43);
        assert(enters == int(active || mode == Damage));
        if (mode == Replacement) {
            w.reset();
            w.u16(6);
            w.u16(msg::CLIENT_OBJECT_LEAVING);
            w.u32(901);
            deliver(110);
            w.reset();
            w.u16(16);
            w.u16(msg::CLIENT_ENTER_OBJECT_REQUIRED);
            w.u32(managerId = 902);
            w.u32(456);
            w.u32(2);
            w.u16(manager::kClassId);
            deliver(120);
            assert(!enters);
            w.reset();
            field(toon::k_toonUp, 43);
            field(toon::k_setHp, 43);
            deliver(133);
        } else if (mode == InTransit || mode == SecondReward) {
            // Either damage is in transit or the first cap had no refill.
            // In both cases the AI starts a real job at the fallback.
            serverHp = mode == InTransit ? hp : 42;
            step(350, 0, 0, 0);
            assert(enters == 1 && due == 30350);
            if (mode == InTransit) {
                step(600, first, 24, 24);
                assert(c.ownStats().hp == 43 && !c.safeZoneEntered_);
                leaveForStreet();
                return;
            }
            w.reset();
            field(toon::k_setMaxHp, serverMax = 44);
            field(toon::k_toonUp, 44);
            field(toon::k_setHp, serverHp = 44);
            deliver(600);
        } else {
            if (mode == Delayed) {
                step(400, 0, 0, 0);
                assert(enters == 1 && !due);
            }
            step(mode == Delayed ? 600 : 133, first, w.size() - first, 24);
        }
        const bool subscribed = active || mode == SecondReward;
        assert(c.ownStats().hp == serverMax && c.safeZoneEntered_ == subscribed);
        w.reset();
        field(toon::k_setHp, serverHp = hp);
        deliver(5100);
        const int expected = 1 + (mode == Delayed || mode == Damage);
        assert(enters == expected);
        assert(due == (active ? 30001u : mode == SecondReward ? 30350u : 35100u));
        step(due - 1, 0, 0, 0);
        assert(c.ownStats().hp == hp);
        w.reset();
        field(toon::k_toonUp, 1);
        field(toon::k_setHp, ++serverHp);
        deliver(due);
        assert(c.ownStats().hp == hp + 1 && enters == expected);
        if (mode == SecondReward) leaveForStreet();
    };
    for (int hp : {42, 0}) {
        for (int split = 12; split <= 23; ++split) {
            run(hp, Split, split);
            run(hp, Damage, split);
        }
        run(hp, Replacement);
        run(hp, InTransit);
        run(hp, SecondReward);
        run(hp, PumpLimit);
        run(hp, Delayed);
        run(hp, ExistingJob);
    }
    conn.shutdown();
    close(peer);
    c.transport_ = nullptr;
}

// Match Book quit: shut down immediately after stop, then inspect the wire.
static void checkQuit(Client& c) {
    Connection conn;
    int peer = connectPeer(conn);
    c.transport_ = &conn;
    c.session_ = conn.session();
    c.state_ = State::InZone;
    c.safeZoneManagerId_ = 901;
    c.safeZoneEntered_ = c.safeZoneExitDue_ = true;
    c.stop();
    conn.shutdown();
    c.transport_ = nullptr;
    uint8_t bytes[15];
    int n = recv(peer, bytes, sizeof(bytes), MSG_WAITALL);
    close(peer);
    assert(n == 14);
    DatagramReader r(bytes, n);
    assert(r.u16() == 8 && r.u16() == msg::CLIENT_OBJECT_SET_FIELD);
    assert(r.u32() == 901 && r.u16() == manager::k_exitSafeZone);
    assert(r.u16() == 2 && r.u16() == msg::CLIENT_DISCONNECT);
    assert(r.ok() && !r.remaining());
}

int main() {
    static Client c;
    Capture out;
    c.transport_ = &out;
    auto enterPlayground = [&] {
        c.ownStats_.hp = 10;
        c.avatarId_ = 123;
        c.shardId_ = 456;
        c.state_ = State::EnterZone;
        c.timeSynced_ = true;
        c.zoneReadyMs_ = 1;
    };
    auto session = [&] {
        c.resetWorld();
        c.session_ = out.session();
        c.cfg_.zoneId = 2000;
        enterPlayground();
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
        if (c.inZone()) c.update(c.now_);
        assert(r.ok() && !r.remaining());
    };
    auto travel = [&](uint32_t zone) {
        assert(c.changeZone(zone));
        const int before = out.enters;
        c.handleInterestDone(c.quietCtx_, 3);
        assert(out.enters == before && !c.inZone());
        c.handleInterestDone(c.zoneCtx_, 3);
        c.update(c.now_);
        assert(c.inZone() && c.zoneId() == zone);
    };
    session();
    c.ownStats_.hp = -1;
    generate(901);
    assert(!out.enters);
    c.update(c.now_);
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
    travel(22000);
    travel(23000);
    travel(24000);
    travel(60000);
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

    const unsigned playgrounds[] = {1000, 2000, 3000, 4000, 5000, 6000, 8000, 9000, 17000};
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
    c.update(c.now_);
    assert(c.inZone() && out.enters == 1);
    out.reject = true;
    generate(903);
    assert(out.enters == 1);
    out.reject = false;
    c.update(31000);
    c.update(32000);
    assert(out.enters == 2 && out.lastManager == 903);
    // Only release one frame of space at a time. A blocked send must
    // survive longer than the reply timeout without advancing or repeating.
    out.locations = out.interests = 0;
    out.space = 9;
    assert(c.changeZone(2200));
    c.update(53000);
    assert(c.changingZone() && out.exits == 1 && !out.locations && !out.interests);
    out.space = 10;
    c.update(53001);
    assert(out.exits == 2 && !out.locations && !out.interests);
    out.space = 16;
    c.update(53002);
    assert(out.locations == 1 && out.location == 1 && !out.interests && !c.quietCtx_);
    c.handleInterestDone(c.nextContext_ - 1, 3);
    out.space = 18;
    c.update(74003);
    assert(c.changingZone() && out.locations == 1 && out.interests == 1 && out.interest == 1);
    c.handleInterestDone(c.quietCtx_, 3);
    assert(out.locations == 1 && !c.zoneCtx_);
    out.space = 16;
    c.update(95004);
    assert(out.locations == 2 && out.location == 2200 && out.interests == 1);
    out.space = 18;
    c.update(116005);
    assert(c.changingZone() && out.interests == 2 && out.interest == 2200);
    c.handleInterestDone(c.zoneCtx_, 3);
    c.update(c.now_);
    assert(out.exits == 2 && out.locations == 2 && c.inZone() && c.zoneId() == 2200);
    out.space = UINT32_MAX;

    travel(2000);
    c.disconnect();
    c.disconnect();
    assert(out.enters == 3 && out.exits == 3 && out.disconnects == 1 && out.exitsAtDisconnect == 3);
    assert(!c.safeZoneManagerId_ && !c.safeZoneEntered_ && !c.safeZonePending_);
    session();
    c.avatarId_ = 124;
    c.shardId_ = 457;
    c.update(c.now_);
    generate(903); // previous district
    assert(out.enters == 3);
    generate(904, 457);
    assert(out.enters == 4 && out.lastManager == 904);
    out.link = Transport::Status::Disconnected;
    c.update(116006);
    assert(c.state_ == State::Backoff && out.exits == 3 && out.disconnects == 1);
    out.link = Transport::Status::Connected;
    assert(!c.safeZoneManagerId_ && !c.safeZoneEntered_ && !c.safeZonePending_);
    session();
    generate(905);
    c.update(c.now_);
    out.rejectExit = out.rejectDisconnect = 2;
    c.stop();
    assert(out.enters == 5 && out.exits == 4 && out.disconnects == 2 && out.exitsAtDisconnect == 4);
    c.rx_ = static_cast<uint8_t*>(malloc(65536));
    assert(c.rx_);
    auto pump = [&](std::initializer_list<Capture::Field> fields, uint32_t elapsed = 1) {
        out.next = fields.begin();
        out.remaining = fields.size();
        c.update(c.now_ + elapsed);
        assert(!out.remaining && c.inZone());
        out.next = nullptr;
    };
    auto fullVisit = [&] {
        out = Capture{};
        session();
        c.ownStats_.hp = c.ownStats_.maxHp = 42;
        generate(901);
        c.update(c.now_);
        assert(c.inZone() && !out.enters);
    };
    // Lose the link during the reward wait, after entry, or with a blocked
    // travel exit. Reuse the same manager number on the next connection.
    enum class Loss { RewardWait, Entered, BlockedExit };
    for (Loss loss : {Loss::RewardWait, Loss::Entered, Loss::BlockedExit}) {
        fullVisit();
        pump({{toon::k_setMaxHp, 43}});
        if (loss != Loss::RewardWait) pump({}, 250);
        if (loss == Loss::BlockedExit) {
            out.rejectExit = 1;
            assert(c.changeZone(3000) && !out.locations && c.safeZoneExitDue_);
        }
        const int before = loss == Loss::RewardWait ? 0 : 1;
        assert(out.enters == before);
        out.link = Transport::Status::Disconnected;
        c.update(c.now_ + 1);
        assert(c.state_ == State::Backoff && !out.exits && !out.disconnects);
        assert(!c.safeZoneManagerId_ && !c.safeZoneEntered_ && !c.safeZoneExitDue_);
        assert(!c.safeZonePending_ && !c.pendingCap_ && !c.provisionalCap_ && !c.capOnlyDeficit_);
        c.update(c.backoffUntil_ - 1);
        assert(c.state_ == State::Backoff);
        c.update(c.backoffUntil_);
        out.link = Transport::Status::Connected;
        c.update(c.now_ + 1);
        assert(c.state_ == State::Connecting && !out.hellos);
        ++out.generation;
        c.update(c.now_ + 1);
        assert(c.state_ == State::Hello && out.hellos == 1);
        // Stand in for login and owner generation without resetting the client.
        enterPlayground();
        c.ownStats_.maxHp = 43;
        pump({});
        assert(c.zoneId() == (loss == Loss::BlockedExit ? 3000u : 2000u));
        assert(out.enters == before && !out.locations && !out.interests);
        generate(901);
        generate(901);
        assert(out.enters == before + 1 && out.lastManager == 901);
        c.disconnect();
        assert(out.exits == 1 && out.exitsAtDisconnect == 1 && out.disconnects == 1);
    }

    // Replace the manager with and without a gap across the millisecond
    // counter wrap. The original reward deadline still applies.
    for (bool leaveFirst : {false, true}) {
        fullVisit();
        c.now_ = UINT32_MAX - 125;
        pump({{toon::k_setMaxHp, 43}});
        pump({}, 200);
        if (leaveFirst) c.handleLeaving(901);
        generate(902);
        if (!leaveFirst) c.handleLeaving(901);
        pump({}, 49);
        assert(!out.enters && !out.exits);
        pump({});
        assert(out.enters == 1 && out.lastManager == 902);
        // A new manager needs its own entry even after the old one accepted.
        if (leaveFirst) c.handleLeaving(902);
        out.reject = true;
        generate(903);
        if (!leaveFirst) c.handleLeaving(902);
        assert(!c.safeZoneEntered_ && !c.safeZoneExitDue_ && c.safeZonePending_);
        out.reject = false;
        pump({});
        assert(out.enters == 2 && out.lastManager == 903 && !out.exits);
        pump({{toon::k_toonUp, 43}, {toon::k_setHp, 43}});
        assert(!c.safeZoneEntered_ && c.safeZoneExitDue_);
        pump({{toon::k_setHp, 41}});
        generate(903);
        assert(out.enters == 3 && out.lastManager == 903);
        travel(2200);
        assert(out.exits == 1 && out.lastManager == 903);
    }
    for (int16_t hp : {42, 0}) {
        fullVisit();
        // MaxHpReward raises the cap and immediately refills the Toon.
        pump({{toon::k_setMaxHp, 43}, {toon::k_toonUp, 43}, {toon::k_setHp, 43}});
        assert(c.ownStats().hp == 43 && c.ownStats().maxHp == 43 && !out.enters);
        pump({{toon::k_setHp, hp}}, 5000);
        assert(out.enters == 1 && out.lastManager == 901);
        pump({}, 29999);
        assert(c.ownStats().hp == hp);
        // The first tick comes from the server 30 seconds after injury.
        pump({{toon::k_toonUp, 1}, {toon::k_setHp, int16_t(hp + 1)}});
        assert(c.ownStats().hp == hp + 1);
        pump({{toon::k_setHp, 0}});
        assert(out.enters == 1 && !out.exits);
    }
    // The refill wait has elapsed, but the pump still has a frame queued.
    fullVisit();
    pump({{toon::k_setMaxHp, 43}});
    Capture::Field backlog[257];
    for (auto& f : backlog) f = {toon::k_setHp, 42};
    backlog[256].value = 43;
    out.next = backlog;
    out.remaining = 257;
    c.update(c.now_ + 500);
    assert(out.remaining == 1 && !out.enters && c.safeZonePending_);
    c.update(c.now_ + 33);
    assert(!out.remaining && !out.enters && !c.safeZonePending_);

    for (int16_t hp : {41, 0, 42}) {
        fullVisit();
        if (hp == 42) {
            pump({{toon::k_setMaxHp, 43}});
            pump({}, 249);
            assert(!out.enters);
            pump({});
            pump({{toon::k_toonUp, 1}, {toon::k_setHp, 43}}, 30000);
        } else pump({{toon::k_setHp, hp}});
        assert(out.enters == 1);
        pump({{toon::k_setHp, 1}, {toon::k_setMaxHp, 44}});
        assert(out.enters == 1 && !out.exits);
    }
    // Bounce at one millisecond per update. Late replies from the last hop
    // must not skip quiet travel or start healing before arrival.
    fullVisit();
    pump({{toon::k_setHp, 0}});
    for (int hop = 0; hop < 128; ++hop) {
        const bool leaving = hop % 2 == 0;
        const uint32_t destination = leaving ? 2200 : 2000;
        const auto stale = c.zoneCtx_;
        const int visits = hop / 2 + 1;
        const int sent = 2 * hop;
        out.space = leaving ? 9 : 15;
        assert(c.changeZone(destination));
        assert(!c.changeZone(3000));
        c.update(c.now_ + 1);
        assert(out.locations == sent && out.interests == sent && out.exits == visits - int(leaving));
        out.space = (leaving ? 10 : 0) + 16 + 18;
        c.update(c.now_ + 1);
        assert(out.exits == visits && out.enters == visits);
        assert(out.locations == sent + 1 && out.location == 1);
        assert(out.interests == sent + 1 && out.interest == 1);
        out.space = UINT32_MAX;
        if (stale) c.handleInterestDone(stale, 3);
        c.handleInterestDone(c.quietCtx_, 2);
        assert(!c.zoneCtx_ && out.locations == sent + 1 && out.interests == sent + 1);
        c.handleInterestDone(c.quietCtx_, 3);
        assert(out.locations == sent + 2 && out.location == destination);
        assert(out.interests == sent + 2 && out.interest == destination);
        c.handleInterestDone(c.quietCtx_, 3);
        c.handleInterestDone(c.zoneCtx_, 2);
        c.update(c.now_ + 1);
        assert(c.changingZone() && out.enters == visits);
        out.space = 9;
        c.handleInterestDone(c.zoneCtx_, 3);
        pump({});
        assert(c.zoneId() == destination && out.enters == visits);
        out.space = UINT32_MAX;
        pump({});
        generate(901);
        assert(out.enters == visits + !leaving && out.exits == visits);
        assert(c.ownStats().hp == 0 && c.safeZoneExitDue_ == !leaving);
    }

    // Quit can interrupt travel on either side of the exit being accepted.
    // Leave no room for a location, then retry the smaller disconnect too.
    for (bool accepted : {false, true}) {
        fullVisit();
        pump({{toon::k_setHp, 41}});
        out.space = accepted ? 10 : 9;
        assert(c.changeZone(2200) && out.exits == int(accepted));
        out.space = UINT32_MAX;
        out.rejectExit = accepted ? 0 : 3;
        out.rejectDisconnect = 3;
        c.disconnect();
        c.disconnect();
        assert(c.state_ == State::Idle && !out.locations && !out.interests);
        assert(!out.rejectExit && !out.rejectDisconnect);
        assert(out.exits == 1 && out.exitsAtDisconnect == 1 && out.disconnects == 1);
    }

    // Even after rearming, a rejected exit must block travel or quit.
    for (bool quit : {false, true}) {
        fullVisit();
        pump({{toon::k_setMaxHp, 43}});
        pump({}, 250);
        pump({{toon::k_toonUp, 43}, {toon::k_setHp, 43}});
        assert(out.enters == 1 && !c.safeZoneEntered_);
        out.rejectExit = 2;
        if (quit) {
            c.disconnect();
            assert(out.exitsAtDisconnect == 1 && out.disconnects == 1);
        } else {
            assert(c.changeZone(2200));
            c.update(c.now_ + 1);
            assert(!out.locations && !out.exits);
            c.update(c.now_ + 1);
            assert(out.exits == 1 && out.location == 1);
        }
    }
    // Each accepted interest gets its own full reply window.
    for (bool quietDone : {false, true}) {
        fullVisit();
        assert(c.changeZone(3000) && c.quietCtx_);
        if (quietDone) {
            c.update(c.now_ + 19999);
            c.handleInterestDone(c.quietCtx_, 3);
            assert(c.zoneCtx_ && out.interests == 2);
        }
        c.update(c.now_ + 20000);
        assert(c.changingZone());
        c.update(c.now_ + 1);
        assert(c.state_ == State::Backoff && c.zoneId() == 3000);
    }
    checkRewards(c);
    checkQuit(c);
    puts("SafeZoneManager playgrounds, travel, grabs, retry, disconnect and district switch passed");
}
