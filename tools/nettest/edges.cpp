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

} // namespace

void testNetworkEdges() {
    framing();
    heartbeat();
}
