// Deterministic host checks using the production rings and protocol pump.
#include <atomic>
#include <cassert>
#include <cstring>
#include <random>
#include <vector>

#define private public
#include "net/connection.h"
#include "net/client.h"
#undef private
#include "net/msg_types.h"

using namespace tt::net;

namespace {

void framing() {
    Connection link;
    std::vector<uint8_t> storage(Connection::kRecvRingSize), out(65535);
    auto& ring = link.recv_;
    ring.init(storage.data(), storage.size());
    // Split the first prefix across both the storage boundary and counter wrap.
    ring.head_ = ring.tail_ = UINT32_MAX;
    std::mt19937 random(0x3d5);
    std::vector<uint8_t> stream;
    for (unsigned i = 0; i < 5000; ++i) {
        unsigned len = i % 100 == 0 ? 65535 : random() % 512;
        if (i % 100 == 1 || i % 100 == 2) len = i % 100 - 1;
        stream.push_back(uint8_t(len));
        stream.push_back(uint8_t(len >> 8));
        while (len--) stream.push_back(uint8_t(random()));
    }
    // Compare arbitrary fragments and coalesced frames with a linear cursor.
    size_t pos = 0, end = 0;
    while (end < stream.size()) {
        size_t n = end ? 1 + random() % 2048 : 1;
        if (n > stream.size() - end) n = stream.size() - end;
        assert(ring.push(stream.data() + end, n));
        end += n;
        while (end - pos >= 2) {
            unsigned len = stream[pos] | (unsigned(stream[pos + 1]) << 8);
            if (end - pos < len + 2) break;
            unsigned cap = random() % 3 ? out.size() : random() % 512;
            int got = link.recvMessage(out.data(), cap);
            if (len < 2 || len > cap) assert(got == -1);
            else assert(got == int(len) && !memcmp(out.data(), stream.data() + pos + 2, len));
            pos += len + 2;
        }
        assert(link.recvMessage(out.data(), out.size()) == 0);
        assert(ring.used() == end - pos);
    }
    assert(pos == end);
}

void heartbeat() {
    Connection link;
    uint8_t storage[8] = {};
    link.send_.init(storage, sizeof(storage));
    link.status_ = Transport::Status::Connected;
    constexpr uint32_t start = UINT32_MAX - 100;
    constexpr uint32_t due = start + Connection::kHeartbeatMs;
    link.lastHeartbeatMs_ = start;
    link.queueHeartbeat(due);
    assert(!link.send_.used());
    link.setHeartbeat(true);
    link.queueHeartbeat(due - 1);
    assert(!link.send_.used());
    const uint8_t body[] = {1, 2, 3};
    assert(!link.sendMessage(body, 1));
    assert(link.sendMessage(body, sizeof(body)));
    link.queueHeartbeat(due);
    assert(link.send_.used() == 5 && link.lastHeartbeatMs_ == start);
    link.send_.consume(5);
    link.queueHeartbeat(due + 1);
    link.queueHeartbeat(due + 2);
    uint8_t frame[4];
    link.send_.peek(frame, sizeof(frame));
    const uint8_t expected[] = {2, 0, msg::CLIENT_HEARTBEAT, 0};
    assert(link.send_.used() == 4 && !memcmp(frame, expected, 4));
    link.setHeartbeat(false);
    link.queueHeartbeat(due + 20000);
    assert(link.send_.used() == 4);
    // A late close from the old socket cannot cancel a newer connect.
    link.connect("127.0.0.1", 7198);
    link.closeSocket("old socket");
    assert(link.status() == Transport::Status::Connecting);
}

void protocol() {
    static Client c;
    Connection link;
    uint8_t incoming[2048], outgoing[1024];
    link.recv_.init(incoming, sizeof(incoming));
    link.send_.init(outgoing, sizeof(outgoing));
    auto receive = [&](uint16_t type, uint32_t context = 0, uint16_t handle = 0) {
        uint8_t bytes[10];
        DatagramWriter w(bytes, sizeof(bytes));
        w.u16(type == msg::CLIENT_DONE_INTEREST_RESP ? 8 : 2);
        w.u16(type);
        if (type == msg::CLIENT_DONE_INTEREST_RESP) {
            w.u32(context);
            w.u16(handle);
        }
        assert(w.ok() && link.recv_.push(bytes, w.size()));
    };
    auto done = [&](uint32_t context, uint16_t handle) {
        receive(msg::CLIENT_DONE_INTEREST_RESP, context, handle);
    };
    assert(c.start(link, ClientConfig{}));
    const uint32_t start = UINT32_MAX - 20000;
    link.status_ = Transport::Status::Connected;
    // The old session is still visible. No HELLO until the session advances.
    c.stateSince_ = start;
    c.update(start);
    assert(!link.sendBacklog() && c.state_ == State::Connecting);
    link.session_ = 1;
    c.update(start);
    assert(c.state_ == State::Hello && !link.heartbeat_);
    receive(msg::CLIENT_HELLO_RESP);
    c.update(start);
    assert(c.state_ == State::Login && link.heartbeat_);

    c.setState(State::Districts);
    c.districtCtx_ = 1;
    done(0, 1);
    done(1, 3);
    c.update(start);
    assert(c.state_ == State::Districts);
    done(1, 1);
    c.update(start);
    assert(c.state_ == State::AvatarList);

    c.setState(State::EnterZone);
    c.shardId_ = 456;
    c.avatarId_ = 123;
    c.ownTutorialAck_ = 1;
    c.nextContext_ = UINT32_MAX;
    c.enterZone();
    assert(c.uberCtx_ == UINT32_MAX && c.zoneCtx_ == 1);
    done(c.uberCtx_, 3);
    done(c.zoneCtx_, 2);
    done(0, 2);
    c.update(start + 20000);
    assert(!c.uberDone_ && !c.zoneDone_);
    done(c.zoneCtx_, 3);
    done(c.uberCtx_, 2);
    c.update(0);
    assert(c.state_ == State::EnterZone && c.zoneDone_ && c.uberDone_);
    done(c.zoneCtx_, 3);
    c.update(2999);
    assert(!c.inZone());
    c.update(3000);
    assert(c.inZone());

    // Only the location fits. Retrying the same list must still send interest.
    link.send_.clear();
    link.send_.commit(sizeof(outgoing) - 16);
    const uint16_t vis[] = {2224, 2225};
    assert(!c.changeStreetCell(2226, vis, 2));
    assert(link.send_.space() == 0 && c.zoneDone_);
    link.send_.clear();
    assert(c.changeStreetCell(2226, vis, 2));
    assert(outgoing[2] == msg::CLIENT_ADD_INTEREST_MULTIPLE && !c.zoneDone_);
    uint32_t old = c.zoneCtx_;
    c.update(4000);
    assert(c.changeStreetCell(2227, vis, 2));
    done(old, 3);
    done(c.zoneCtx_, 2);
    c.update(24000);
    assert(c.inZone() && !c.zoneDone_);
    done(c.zoneCtx_, 3);
    c.update(24001);
    assert(c.inZone() && c.zoneDone_);

    c.update(UINT32_MAX - 20500);
    assert(c.changeZone(3000));
    done(c.quietCtx_, 2);
    c.update(UINT32_MAX - 500);
    assert(c.state_ == State::ChangingZone && !c.quietDone_);
    c.update(UINT32_MAX - 499);
    assert(c.state_ == State::Backoff && c.zoneId() == 3000);
    c.update(499);
    assert(c.state_ == State::Backoff);
    c.update(500);
    assert(c.state_ == State::Connecting);
    link.session_ = 2;
    link.status_ = Transport::Status::Connected;
    link.send_.clear();
    c.update(501);
    assert(c.state_ == State::Hello && outgoing[2] == msg::CLIENT_HELLO);

    // A truncated reason cannot turn an ordinary close into a fatal eject.
    const uint8_t truncated[] = {4, 0, msg::CLIENT_EJECT, 0, 124, 0};
    assert(link.recv_.push(truncated, sizeof(truncated)));
    c.update(502);
    assert(c.state_ == State::Hello);
    for (int i = 0; i < 256; ++i) receive(msg::CLIENT_HEARTBEAT);
    const uint8_t eject[] = {6, 0, msg::CLIENT_EJECT, 0, 124, 0, 0, 0};
    assert(link.recv_.push(eject, sizeof(eject)));
    link.status_ = Transport::Status::Disconnected;
    c.update(503);
    assert(c.state_ == State::Hello);
    c.update(504);
    assert(c.state_ == State::Failed && c.ejectCode_ == 124);

    // Visibility updates run while already in zone. A missing response must
    // still cause recovery, even if the server sends unrelated traffic.
    assert(c.connect());
    link.session_ = 3;
    link.status_ = Transport::Status::Connected;
    link.send_.clear();
    c.update(1000);
    c.setState(State::InZone);
    c.shardId_ = 456;
    c.avatarId_ = 123;
    const uint32_t rooms[] = {62001, 62002};
    assert(c.setLevelVisibility(62000, rooms, 2));
    receive(msg::CLIENT_HEARTBEAT);
    c.update(21000);
    assert(c.inZone());
    c.update(21001);
    assert(c.state_ == State::Backoff && c.zoneId() < 61000);
    c.stop();
}

} // namespace

void testNetworkEdges() {
    framing();
    heartbeat();
    protocol();
}
