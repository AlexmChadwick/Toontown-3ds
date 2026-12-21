// Host-only golf replay. Feed the actual client valid course updates and hand
// the elected recorder's movie to another participant through memory.
#include <cassert>
#include <cstdio>
#include <cstring>
#include <type_traits>

#define private public
#include "net/client.h"
#undef private
#include "game/golf_logic.h"
#include "net/msg_types.h"

using namespace tt::net;
namespace hole = tt::dc::DistributedGolfHole;

constexpr uint32_t kHoleId = 9010, kRecorder = 123, kViewer = 456, kGolfer = 789;
// 1.004 seconds stored as float and multiplied back truncates to 1003 ms.
constexpr uint32_t kCycleMs = 1004;
static_assert(std::is_same_v<decltype(GolfHole::recordCycleMs), uint32_t>);

struct Capture : Transport {
    void connect(const char*, uint16_t) override {}
    void disconnect() override {}
    Status status() const override { return Status::Connected; }
    uint32_t session() const override { return 1; }
    const char* lastError() const override { return ""; }
    int recvMessage(uint8_t*, uint32_t) override { return 0; }
    void setHeartbeat(bool) override {}

    uint8_t bytes[4096];
    uint32_t size = 0;
    bool sendMessage(const uint8_t* data, uint32_t len) override {
        assert(!size && len <= sizeof(bytes));
        std::memcpy(bytes, data, len);
        size = len;
        return true;
    }
    DatagramReader take(uint16_t field) {
        DatagramReader r(bytes, size);
        size = 0;
        assert(r.u16() == msg::CLIENT_OBJECT_SET_FIELD && r.u32() == kHoleId);
        assert(r.u16() == field && r.ok());
        return r;
    }
};

static void receive(Client& client, const DatagramWriter& w, EventType type) {
    assert(w.ok());
    DatagramReader r(w.data(), w.size());
    client.handleMessage(r);
    assert(r.ok() && !r.remaining());
    Event e;
    assert(client.pollEvent(e) && e.type == type && e.doId == kHoleId);
    assert(!client.pollEvent(e));
}

static void enter(Client& client, Capture& wire, uint32_t avatar) {
    client.transport_ = &wire;
    client.avatarId_ = avatar;
    client.cfg_.zoneId = 61000;
    client.shardId_ = 321;
    client.state_ = State::InZone;
    client.session_ = wire.session();

    uint8_t data[64];
    DatagramWriter w(data, sizeof(data));
    w.u16(msg::CLIENT_ENTER_OBJECT_REQUIRED);
    w.u32(kHoleId); w.u32(client.shardId_); w.u32(client.zoneId());
    w.u16(hole::kClassId);
    w.i8(18); w.u32(10000); w.u32(9000);
    w.u16(12); w.u32(kRecorder); w.u32(kViewer); w.u32(kGolfer);
    receive(client, w, EventType::GolfHoleUp);
    const auto* h = client.golfHole();
    assert(h && h->holeId == 18 && h->courseDoId == 9000 && h->numGolfers == 3);
}

template<class Body>
static void update(Client& client, uint16_t field, Body body) {
    uint8_t data[4096];
    DatagramWriter w(data, sizeof(data));
    w.u16(msg::CLIENT_OBJECT_SET_FIELD); w.u32(kHoleId); w.u16(field);
    body(w);
    receive(client, w, EventType::GolfHoleState);
}

static void done(Client& client, Capture& wire) {
    assert(client.sendGolfTurnDone());
    auto r = wire.take(hole::k_turnDone);
    assert(r.ok() && !r.remaining());
}

int main() {
    static Client recorder, viewer;
    Capture outgoing, playback;
    enter(recorder, outgoing, kRecorder);
    enter(viewer, playback, kViewer);

    // PhysicsWorldBase.getCommonObjectData starts with the clock, followed
    // by each mover's pose, angular velocity and linear velocity.
    uint8_t common[2 * 54];
    DatagramWriter state(common, sizeof(common));
    state.u8(0); state.u8(0); state.i32(kCycleMs * 100);
    for (int i = 0; i < 12; ++i) state.i32(0);
    state.u8(0); state.u8(1);
    state.i32(250000); state.i32(-375000); state.i32(50000);
    state.i32(100000); state.i32(0); state.i32(0); state.i32(0);
    state.i32(0); state.i32(0); state.i32(150000);
    state.i32(0); state.i32(0); state.i32(0);
    assert(state.ok() && state.size() == sizeof(common));

    // Reuse the cycle time for a full recording, a rewind and the old
    // handheld format with a zero spin for every retained position.
    tt::golf::Movie movie;
    for (uint32_t seq = 1; seq <= 3; ++seq) {
        auto turn = [](DatagramWriter& w) { w.u32(kGolfer); };
        update(recorder, hole::k_golfersTurn, turn);
        update(viewer, hole::k_golfersTurn, turn);
        const auto& h = *recorder.golfHole();
        assert(h.turnOpen && !h.recordPending && h.currentGolfer == int(kGolfer));
        update(recorder, hole::k_assignRecordSwing, [&](DatagramWriter& w) {
            w.u32(kGolfer); w.u32(kCycleMs); w.i32(45);
            w.i32(1000); w.i32(-1000); w.i32(250);
            w.i32(800); w.i32(600);
            w.blob(common, sizeof(common));
        });
        assert(h.recordPending && !h.turnOpen && h.recordSeq == seq);
        assert(h.recordAvatar == kGolfer && h.recordCycleMs == kCycleMs && h.recordPower == 45);
        assert(h.ballX == 1 && h.ballY == -1 && h.ballZ == .25f);
        assert(h.recordDirX == .8f && h.recordDirY == .6f);
        assert(h.recordCommonBytes == sizeof(common) && !std::memcmp(h.recordCommon, common, sizeof(common)));

        movie.count = seq == 2 ? 1 : 120;
        for (int i = 0; i < movie.count; ++i) {
            movie.frameIds[i] = i * 7;
            movie.frames[i].x = 1 + i / 8.0f;
            movie.frames[i].y = -1 + i / 16.0f;
            movie.frames[i].z = .25f + i / 32.0f;
        }
        if (seq == 1) {
            movie.spinCount = 80;
            movie.spin[0] = {0, 0, 0, 0};
            movie.spin[1] = {1.5f, -2.25f, 3.0f, 5};
            for (uint16_t i = 2; i < 79; ++i)
                movie.spin[i] = {0, 0, 0, uint16_t(10 * i)};
            movie.spin[79] = {0, 0, 0, 833};
            movie.firstTouchedFrame = 610;
            movie.touchedFrame = 629;
        } else {
            movie.spinCount = movie.firstTouchedFrame = movie.touchedFrame = 0;
        }
        assert(recorder.sendGolfMovie(h.recordCycleMs, h.recordAvatar, movie));
        auto r = outgoing.take(hole::k_ballMovie2AI);
        const auto* body = r.cursor();
        const auto bodySize = r.remaining();
        assert(r.u32() == kCycleMs && r.u32() == kGolfer);
        // Stock startBallPlayback indexes entries 0 and 1 of both tracks.
        // A one-point recovery therefore needs a stationary hold on the wire.
        const int encoded = movie.count == 1 ? 2 : movie.count;
        assert(r.u16() == encoded * 14);
        for (int i = 0; i < encoded; ++i) {
            const int sample = movie.count == 1 ? 0 : i;
            assert(r.i16() == (movie.count == 1 ? i : i * 7));
            assert(r.i32() == 100000 + sample * 12500);
            assert(r.i32() == -100000 + sample * 6250 && r.i32() == 25000 + sample * 3125);
        }
        if (seq == 1) {
            assert(r.u16() == 80 * 14);
            assert(!r.i16() && !r.i32() && !r.i32() && !r.i32());
            assert(r.i16() == 5 && r.i32() == 150000 && r.i32() == -225000 && r.i32() == 300000);
            for (int i = 2; i < 79; ++i)
                assert(r.i16() == 10 * i && !r.i32() && !r.i32() && !r.i32());
            assert(r.i16() == 833 && !r.i32() && !r.i32() && !r.i32());
            assert(!r.u16() && r.u16() == 629 && r.u16() == 610);
        } else {
            assert(r.u16() == encoded * 14);
            for (int i = 0; i < encoded; ++i)
                assert(r.i16() == (seq == 2 ? i : i * 7) && !r.i32() && !r.i32() && !r.i32());
            assert(!r.u16() && !r.u16() && !r.u16());
        }
        assert(r.u16() == sizeof(common));
        const Bytes echo = r.fixed(sizeof(common));
        assert(r.ok() && !r.remaining() && !std::memcmp(echo.data, common, sizeof(common)));

        // The AI broadcasts the payload to everyone except the recorder.
        update(viewer, hole::k_ballMovie2Client, [&](DatagramWriter& w) { w.bytes(body, bodySize); });
        const auto& seen = *viewer.golfHole();
        assert(seen.pathCount == encoded);
        assert(seen.spinCount == (seq == 1 ? 80 : seq == 2 ? 2 : 0));
        assert(seen.touchedFrame == movie.touchedFrame && seen.firstTouchedFrame == movie.firstTouchedFrame);
        if (seq == 1) {
            assert(seen.spin[1].x == 1.5f && seen.spin[1].y == -2.25f && seen.spin[1].z == 3);
            assert(seen.spin[1].frame == 5 && seen.spin[79].frame == 833);
        }
        assert(seen.swingSeq == seq && seen.movieAvatar == kGolfer && !seen.turnOpen);
        const auto& end = movie.frames[seq == 2 ? 0 : 118];
        assert(seen.ballX == end.x && seen.ballY == end.y && seen.ballZ == end.z);
        done(recorder, outgoing);
        done(viewer, playback);
    }

    update(viewer, hole::k_golfersTurn, [](DatagramWriter& w) { w.u32(kViewer); });
    update(viewer, hole::k_setTimingCycleLength, [](DatagramWriter& w) { w.u32(10000); });
    assert(viewer.sendGolfSwing(31004, 40, 1, -1, .25f, 0, 1, 375));
    auto swing = playback.take(hole::k_postSwingState);
    assert(swing.u32() == 1004 && swing.i32() == 40);
    assert(swing.i32() == 1000 && swing.i32() == -1000 && swing.i32() == 250);
    assert(swing.i32() == 0 && swing.i32() == 1000);
    assert(swing.u16() == 375 && swing.u16() == 0 && swing.ok() && !swing.remaining());
    std::puts("Golf turn replay passed");
}
