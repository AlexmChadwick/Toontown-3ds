"""Host replay of GolfSession's production event loop with an in-memory client."""
import subprocess
import tempfile
import unittest
from pathlib import Path

# Use the actual course and hole methods without linking the hardware renderer.
# Keep the real movie, reduction and wire types. Stub the recorder, transport and GPU.
HOST = r"""
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include "game/golf_logic.h"
#include "net/client.h"
#define TT_LOG(...) ((void)0)
constexpr unsigned KEY_A = 1, KEY_B = 2;
struct circlePosition { int dx = 0, dy = 0; };
struct C3D_FQuat { unsigned rotations = 0; };
struct C3D_FVec { float x, y, z; };
C3D_FQuat Quat_Identity() { return {}; }
C3D_FVec FVec3_New(float x, float y, float z) { return {x, y, z}; }
C3D_FQuat Quat_Rotate(C3D_FQuat q, C3D_FVec, float, bool) { ++q.rotations; return q; }
C3D_FQuat Quat_Normalize(C3D_FQuat q) { return q; }
namespace tt::gpu { void fenceForZoneLoad() {} }
#include "game/golf_layouts.h"
namespace tt::world {
namespace golf {
using ::tt::golf::layout;
using ::tt::golf::Ball;
using ::tt::golf::Movie;
using ::tt::golf::Reduction;
using ::tt::golf::spinAt;
unsigned starts = 0;
struct Recording {
    template <class... Args> void start(Movie& m, Args&&...) {
        ++starts;
        m.count = 2;
        m.frameIds[0] = 0;
        m.frameIds[1] = 90;
        m.frames[0] = {12, 13, 14};
        m.frames[1] = {99, 98, 97};
    }
    template <class... Args> bool advance(Args&&...) { return true; }
};
}
namespace net {
namespace plat { uint32_t nowMs() { return 0; } }
enum class EventType { GolfKartUp, GolfKartState, GolfZone, GolfCourseUp, GolfHoleUp,
                       GolfHoleState, GolfCourseExit, GolfCourseState };
struct Event { EventType type; uint32_t doId = 100; };
using ::tt::net::GolfHole;
struct Course { bool exiting = false, reward = false; };
struct Kart { int courseId = 0; };
struct Client {
    GolfHole hole;
    Course course;
    int joins = 0, ready = 0, holes = 0, tees = 0, movies = 0, rewards = 0, turns = 0;
    unsigned avatarId() { return 42; }
    Kart* golfKart() { return nullptr; }
    Course* golfCourse() { return &course; }
    GolfHole* golfHole() { return &hole; }
    void changeZone(unsigned) {}
    bool sendGolfJoined() { if (busy) return false; ++joins; return true; }
    bool sendGolfReadyCourse() { ++ready; return true; }
    bool sendGolfReadyHole() { ++holes; return true; }
    bool sendGolfTee(int) { ++tees; return true; }
    bool busy = false;
    unsigned cycle = 0, golfer = 0, swings = 0, exits = 0;
    bool sendGolfMovie(unsigned ms, unsigned avatar, const golf::Movie&) {
        if (busy) return false;
        ++movies;
        cycle = ms;
        golfer = avatar;
        return true;
    }
    bool sendGolfDoneReward() { ++rewards; return true; }
    uint16_t aim = 0;
    bool sendGolfSwing(uint32_t, int, float, float, float, float, float, uint16_t time) {
        ++swings; aim = time; return true;
    }
    bool sendGolfExitCourse() { ++exits; return true; }
    bool sendGolfTurnDone() { if (busy) return false; ++turns; return true; }
};
}
using LoadTicket = unsigned;
enum class LoadStatus { Ready, Pending };
struct AssetLoader {
    static inline bool busy = false;
    static inline int cancels = 0;
    struct FileBytes { std::unique_ptr<unsigned char[]> data; unsigned size = 8; };
    static unsigned requestRead(const char*) { return 42; }
    static LoadStatus poll(unsigned) { return busy ? LoadStatus::Pending : LoadStatus::Ready; }
    static void cancel(unsigned) { ++cancels; }
    static bool takeRead(unsigned, FileBytes&) { return !busy; }
};
struct Asset {
    bool loadBytes(const unsigned char*, unsigned) { return true; }
    bool loading = false;
    bool loaded() const { return true; }
    bool pending(const Asset*) const { return loading; }
    void unload() {}
    void clear() {}
    bool load(const char*) { return true; }
    bool loadOrRetry(Asset&, const char*) { return true; }
};
struct GolfSession {
    Asset assetBatch_, hole_, kart_, physics_, ballModel_;
    SESSION_FIELDS
    bool active_ = false, swung_ = false, sentJoined_ = false, sentCourseReady_ = false;
    bool sentHoleReady_ = false, sentTee_ = false, sentRewardDone_ = false;
    bool waitingMovie_ = false, canSwing_ = false;
    unsigned holeId_ = 0, recordedSeq_ = 0, playedSeq_ = 0, retryMs_ = 0;
    void acceptShot(net::Client&, const net::GolfHole&, uint32_t);
    float aim_ = 0, power_ = 50, ballX_ = 0, ballY_ = 0, ballZ_ = 0;
    uint32_t zone_ = 0, startedMs_ = 0, swingMs_ = 0, returnPending_ = 0, returnZone_ = 17000;
    char title_[128], lines_[3][128];
    void shutdown();
    void begin(net::Client&, uint32_t, int8_t, uint32_t);
    void loadHole(int);
    void setText();
    void handleEvent(const net::Event&, net::Client&, uint32_t);
    void update(net::Client&, const circlePosition&, uint32_t, float, uint32_t);
};
}
"""

REPLAY = r"""
}
int main() {
    using namespace tt::world;
    using E = net::EventType;
    GolfSession session;
    net::Client c;
    c.hole.doId = 100;
    c.hole.holeId = 3;
    c.hole.currentGolfer = c.hole.recordAvatar = 42;
    c.hole.recordPower = 50;
    c.hole.recordDirY = 1;
    c.hole.recordSeq = 1;
    c.hole.recordPending = c.hole.choosingTee = true;
    auto event = [&](E type) { session.handleEvent({type}, c, 100); };
    auto twice = [&](E type) { event(type); event(type); };
    // A burst of fields is consumed by the next update, once per frame.
    auto holeFrame = [&](uint32_t now) {
        session.handleEvent({E::GolfHoleState}, c, now);
        session.handleEvent({E::GolfHoleState}, c, now);
        session.update(c, {}, 0, 0, now);
    };
    int failures = 0;
    auto check = [&](const char* name, int actual, int expected) {
        if (actual == expected) return;
        std::fprintf(stderr, "%s: got %d, expected %d\n", name, actual, expected);
        ++failures;
    };

    check("unknown hole", golf::layout(-1) == nullptr && golf::layout(36) == nullptr, 1);
    for (int n = 0; n < 36; ++n) {
        session.loadHole(n);
        const auto* m = golf::layout(n);
        check("tee", session.ballX_ == m->x && session.ballY_ == m->y && session.ballZ_ == m->z, 1);
        check("initial aim", std::isfinite(session.aim_), 1);
    }
    // Same course, same hole ID and cycle, but distinct hole generations.
    event(E::GolfZone);
    twice(E::GolfCourseUp);
    for (int hole = 1; hole <= 2; ++hole) {
        event(E::GolfHoleUp);
        holeFrame(100);
        check("hole ready", c.holes, hole);
        check("tee per hole", c.tees, hole);
        check("cycle zero per hole", c.movies, hole);
    }
    c.hole.recordCycleMs = 4500;
    ++c.hole.recordSeq;
    holeFrame(100);
    check("next movie on same hole", c.movies, 3);
    twice(E::GolfCourseUp);
    check("one join per course", c.joins, 1);
    check("one ready per course", c.ready, 1);
    c.course.reward = true;
    twice(E::GolfCourseState);
    check("first reward", c.rewards, 1);

    // A second trip can use the same course and the previous movie's cycle.
    session.shutdown();
    c.course.reward = false;
    event(E::GolfZone);
    twice(E::GolfCourseUp);
    event(E::GolfHoleUp);
    holeFrame(100);
    c.course.reward = true;
    twice(E::GolfCourseState);
    check("second join", c.joins, 2);
    check("second ready", c.ready, 2);
    check("second course tee", c.tees, 3);
    check("second course movie", c.movies, 4);
    check("second reward", c.rewards, 2);

    // A new course must not acknowledge an old swing while waiting for its first hole.
    c.course.reward = false;
    session.begin(c, 100, 0, 300);
    event(E::GolfCourseUp);
    event(E::GolfHoleUp);
    c.hole.choosingTee = c.hole.recordPending = false;
    c.hole.turnOpen = true;
    session.update(c, {}, KEY_A, 0, 500);
    check("swing before interruption", c.swings, 1);
    c.hole.turnOpen = false;
    c.hole.recordPending = c.hole.choosingTee = true;
    session.begin(c, 101, 0, 600);
    session.update(c, {}, 0, 0, 2000);
    check("old turn acknowledgement", c.turns, 0);
    check("ignore stale assignment until hole arrives", c.movies, 4);
    c.swings = 0;
    event(E::GolfCourseUp);
    // The AI chooses one recorder for the current golfer. Keep the
    // recorder's own position and handle a queued packet just once.
    event(E::GolfHoleUp);
    const float teeX = session.ballX_;
    c.hole.choosingTee = false;
    c.hole.currentGolfer = c.hole.recordAvatar = 84;
    c.hole.recordCycleMs = 16777217;
    auto before = tt::world::golf::starts;
    c.busy = true;
    holeFrame(100);
    session.update(c, {}, KEY_A, 0, 349);
    check("blocked movie", c.movies, 4);
    c.busy = false;
    session.update(c, {}, KEY_A, 0, 350);
    holeFrame(350);
    check("no repeated physics on retry", tt::world::golf::starts - before, 1);
    check("peer recording", c.movies, 5);
    check("recorder replies for golfer", c.golfer, 84);
    check("exact milliseconds", c.cycle, 16777217);
    check("own tee unchanged", session.ballX_ == teeX, 1);
    check("out of turn", c.swings, 0);
    c.busy = true;
    session.update(c, {}, 0, 0, 1550);
    check("queued ack", c.turns, 0);
    c.busy = false;
    session.update(c, {}, 0, 0, 1551);
    session.update(c, {}, 0, 0, 1552);
    check("recorder ack", c.turns, 1);

    c.hole.recordPending = false;
    c.hole.currentGolfer = 42;
    c.hole.turnOpen = true;
    session.update(c, {}, KEY_A, 0, 1600);
    session.update(c, {}, KEY_A, 0, 3000);
    check("one swing", c.swings, 1);
    check("no premature ack", c.turns, 1);
    c.hole.turnOpen = false;
    c.hole.pathCount = 2;
    c.hole.path[0] = {0, 14, 0, 0};
    c.hole.path[1] = {90, 20, 0, 0};
    c.hole.spinCount = 2;
    c.hole.spin[0] = {0, 1, 0, 0};
    c.hole.spin[1] = {90, 1, 0, 0};
    c.hole.movieAvatar = 42;
    c.hole.ballX = 17;
    ++c.hole.swingSeq;
    holeFrame(3100);
    session.update(c, {}, 0, 0, 3600);
    check("bounded spin catch-up", session.rotation_.rotations, 9);
    check("interpolated at half a second", session.view_.x, 17);
    session.update(c, {}, 0, 0, 4300);
    check("own landing", session.ballX_, 17);
    check("local ack", c.turns, 2);
    c.hole.movieAvatar = 84;
    c.hole.ballX = 26;
    ++c.hole.swingSeq;
    holeFrame(4400);
    session.update(c, {}, 0, 0, 5600);
    check("peer landing kept separate", session.ballX_, 17);
    check("observer ack", c.turns, 3);
    c.hole.recordPending = true;
    c.hole.recordAvatar = 42;
    ++c.hole.recordSeq;
    holeFrame(5700);
    check("new shot with same cycle", c.movies, 6);
    check("recorder uses penultimate frame", session.ballX_, 12);
    session.update(c, {}, KEY_B, 0, 5800);
    check("leave course", c.exits, 1);
    event(E::GolfCourseExit);
    check("exit preserved after removal", session.returnPending_, 17000);
    session.begin(c, 200, 1, 5900);
    c.busy = true;
    event(E::GolfCourseUp);
    check("ready never precedes join", c.ready, c.joins);
    c.busy = false;
    session.assetBatch_.loading = true;
    // A fresh network generation has no movie from the previous course.
    c.hole = {};
    c.hole.doId = 100;
    c.hole.holeId = 3;
    c.hole.currentGolfer = 42;
    c.hole.turnOpen = true;
    event(E::GolfHoleUp);
    session.update(c, {}, KEY_A, 0, 6000);
    check("no swing before publication", c.swings, 1);
    check("deferred join", session.sentCourseReady_, 1);
    check("deferred hole", session.sentHoleReady_, 0);
    AssetLoader::busy = true;
    session.assetBatch_.loading = false;
    session.update(c, {}, KEY_A, 0, 6050);
    check("wait for asynchronous collision data", session.sentHoleReady_, 0);
    check("no early shot", c.swings, 1);
    const int previous = AssetLoader::cancels;
    event(E::GolfHoleUp);
    check("cancel superseded read", AssetLoader::cancels - previous, 1);
    AssetLoader::busy = false;
    session.update(c, {}, 0, 0, 6100);
    session.update(c, {}, KEY_A, 0, 7830);
    check("elapsed centiseconds", c.aim, 173);
    event(E::GolfHoleUp);
    session.update(c, {}, 0, 0, 8000);
    session.update(c, {}, 0, 0, 68000);
    check("timeout aim", c.aim, 6000);
    check("timeout swing", c.swings, 3);
    event(E::GolfHoleUp);
    session.update(c, {}, 0, 0, 70000);
    session.update(c, {}, 0, 0, 130000);
    check("second timeout leaves", c.exits, 2);
    return failures ? 1 : 0;
}
"""


class GolfSessionReplay(unittest.TestCase):
    def test_repeated_holes_and_courses(self):
        source_dir = Path(__file__).resolve().parents[1] / 'source'
        source = (source_dir / 'world/golf.cpp').read_text()
        header = (source_dir / 'world/golf.h').read_text()
        fields = header[header.index('    void ready('):header.index('    void acceptShot(')]
        methods = source[source.index('namespace tt::world {'):source.index('void GolfSession::draw(')]
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / 'golf-session'
            subprocess.run(['c++', '-std=c++17', '-I', str(source_dir),
                            str(source_dir / 'game/golf_logic.cpp'), '-x', 'c++', '-', '-o', str(binary)],
                           input=HOST.replace("SESSION_FIELDS", fields) + methods + REPLAY, text=True, check=True)
            run = subprocess.run([str(binary)], capture_output=True, text=True, check=False)
            self.assertEqual(run.returncode, 0, run.stderr)


if __name__ == '__main__':
    unittest.main()
