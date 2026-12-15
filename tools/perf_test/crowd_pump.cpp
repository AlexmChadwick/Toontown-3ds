// Offline, opt-in measurement of Client::update. Replay a full crowd at
// both display rates. See docs/net-interop-20261214.md for build flags.
#include <cassert>
#include <cstdio>
#include <cstring>
#include <ctime>
#define private public
#include "net/client.h"
#undef private
#include "net/connection.h"
#include "net/msg_types.h"

using namespace tt::net;
namespace toon = tt::dc::DistributedToon;

struct Tape : Transport {
    void connect(const char*, uint16_t) override {}
    void disconnect() override {}
    Status status() const override { return Status::Connected; }
    uint32_t session() const override { return 1; }
    const char* lastError() const override { return ""; }
    bool sendMessage(const uint8_t*, uint32_t) override { ++outbound; return true; }
    void setHeartbeat(bool) override {}
    int recvMessage(uint8_t* out, uint32_t cap) override {
        if (cursor == count) return 0;
        const auto size = lengths[cursor];
        assert(size <= cap);
        memcpy(out, bytes[cursor++], size);
        return int(size);
    }
    // Each peer moves at 5 Hz and sends two animation changes and one
    // Laff update per 10 seconds. Spread the sends over different frames.
    void prepare(const Client& c, unsigned frame, unsigned rate, uint32_t now) {
        cursor = count = 0;
        for (unsigned i = 0; i < kMaxRemoteToons; ++i) {
            const unsigned tick = (frame + i * 25) % (10 * rate);
            if (tick % (rate / 5) && tick != 31 && tick != 91 && tick != 179) continue;
            DatagramWriter w(bytes[count], sizeof(bytes[count]));
            w.u16(msg::CLIENT_OBJECT_SET_FIELD);
            w.u32(c.remoteToonSlot(i).doId);
            if (tick == 31 || tick == 91) {
                w.u16(toon::k_setAnimState);
                w.string(tick == 31 ? "jumpAirborne" : "Happy");
                w.i16(1000);
                w.i16(c.networkTime(now - 30));
            } else if (tick == 179) {
                w.u16(toon::k_setHp);
                w.i16(30 + i % 10);
            } else {
                w.u16(tt::dc::DistributedSmoothNode::k_setSmPosHpr);
                for (int part = 0; part < 6; ++part) w.i16(i * 10 + part);
                w.i16(c.networkTime(now - 30));
            }
            assert(w.ok());
            lengths[count++] = w.size();
        }
    }
    uint8_t bytes[kMaxRemoteToons][32]{};
    uint32_t lengths[kMaxRemoteToons]{};
    int cursor = 0, count = 0, outbound = 0;
};

static void run(unsigned rate, bool moving) {
    static Client c;
    static uint8_t rx[65536];
    Tape tape;
    c.transport_ = &tape;
    c.rx_ = rx;
    c.state_ = State::InZone;
    c.session_ = tape.session();
    c.cfg_.zoneId = kTtcPlayground;
    c.cfg_.badges = c.cfg_.groups = true;
    c.avatarId_ = 123;
    c.timeSynced_ = true;
    c.platform_.announced = true;
    c.platform_.own = kPlatformN3ds;
    c.numToons_ = kMaxRemoteToons;
    for (int i = 0; i < kMaxRemoteToons; ++i) {
        auto& t = c.toons_[i];
        t = {};
        t.doId = 8000 + i;
        t.active = true;
        c.platform_.book.set(t.doId, kPlatformWeb, 0);
    }
    constexpr unsigned seconds = 3 * 60 * 60;
    const unsigned frames = seconds * rate;
    const auto initial = c.msgsIn_;
    unsigned poses = 0, animations = 0, badges = 0;
    const auto start = std::clock();
    for (unsigned i = 0; i < frames; ++i) {
        const uint32_t now = 20000 + i * 1000 / rate;
        if (moving) tape.prepare(c, i, rate, now);
        c.update(now);
        Event ev;
        while (c.pollEvent(ev)) {
            const auto* t = c.findToon(ev.doId);
            assert(t);
            if (ev.type == EventType::Pose) {
                assert(t->sampleMs == now - 30 && t->x == float(t->doId - 8000));
                ++poses;
            } else {
                assert(ev.type == EventType::Anim && t->animRate == 1);
                ++animations;
            }
        }
        for (const auto& t : c.toons_) badges += c.badgePlatformFor(t.doId) == kPlatformWeb;
    }
    const double ns = (std::clock() - start) * 1e9 / CLOCKS_PER_SEC / frames;
    const unsigned periods = moving ? seconds / 10 * kMaxRemoteToons : 0;
    assert(poses == 50 * periods && animations == 2 * periods);
    assert(c.msgsIn_ - initial == 53 * periods && !c.droppedEvents() && !tape.outbound);
    assert(badges == frames * kMaxRemoteToons);
    for (int i = 0; moving && i < kMaxRemoteToons; ++i) assert(c.toons_[i].hp == 30 + i % 10);
    std::printf("%u Hz %s, %u messages, %u badges, %.1f host CPU ns/tick\n",
                rate, moving ? "moving" : "idle", 53 * periods, badges, ns);
    c.transport_ = nullptr;
}

int main() {
    run(30, false);
    run(60, false);
    run(30, true);
    run(60, true);
}
