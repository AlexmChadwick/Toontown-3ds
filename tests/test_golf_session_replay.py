"""Host replay of GolfSession's production event loop with an in-memory client."""
from pathlib import Path
import subprocess
import tempfile
import unittest


# Use the actual course and hole methods without linking the hardware renderer.
# The doubles count calls only. They never open files, a socket or a GPU device.
HOST = r"""
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#define TT_LOG(...) ((void)0)
constexpr unsigned KEY_A = 1, KEY_B = 2;
struct circlePosition { int dx = 0, dy = 0; };
namespace tt::gpu { void frameSync() {} }
#include "game/golf_layouts.h"
namespace tt::world {
namespace golf {
using ::tt::golf::layout;
struct Movie { unsigned count = 0; };
struct Ball { float x, y, z; };
template <class... Args> void recordSwing(Args&&...) {}
}
namespace net {
enum class EventType { GolfKartUp, GolfKartState, GolfZone, GolfCourseUp, GolfHoleUp,
                       GolfHoleState, GolfCourseState };
struct Event { EventType type; uint32_t doId = 100; };
struct GolfHole {
    int holeId = 3, currentGolfer = 42, recordPower = 50;
    unsigned recordAvatar = 42, swingSeq = 0;
    bool recordPending = true;
    float ballX = 0, ballY = 0, ballZ = 0, recordCycle = 0, recordDirX = 0, recordDirY = 1;
};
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
    bool sendGolfJoined() { ++joins; return true; }
    bool sendGolfReadyCourse() { ++ready; return true; }
    bool sendGolfReadyHole() { ++holes; return true; }
    bool sendGolfTee(int) { ++tees; return true; }
    bool sendGolfMovie(float, unsigned, const golf::Movie&) { ++movies; return true; }
    bool sendGolfDoneReward() { ++rewards; return true; }
    bool sendGolfSwing(float, int, float, float, float, float, float) { return true; }
    void sendGolfExitCourse() {}
    void sendGolfTurnDone() { ++turns; }
};
}
struct Asset {
    bool loaded() const { return false; }
    void unload() {}
    void clear() {}
    bool load(const char*) { return true; }
    bool load(Asset&, const char*) { return true; }
};
struct GolfSession {
    Asset assetBatch_, hole_, kart_, physics_;
    bool active_ = false, swung_ = false, sentJoined_ = false, sentCourseReady_ = false;
    bool sentHoleReady_ = false, sentTee_ = false, sentRewardDone_ = false;
    float recordedCycle_ = -1, aim_ = 0, power_ = 50, ballX_ = 0, ballY_ = 0, ballZ_ = 0;
    uint32_t zone_ = 0, startedMs_ = 0, swingMs_ = 0, returnPending_ = 0, returnZone_ = 0;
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
    auto event = [&](E type) { session.handleEvent({type}, c, 100); };
    auto twice = [&](E type) { event(type); event(type); };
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
        twice(E::GolfHoleState);
        check("hole ready", c.holes, hole);
        check("tee per hole", c.tees, hole);
        check("cycle zero per hole", c.movies, hole);
    }
    c.hole.recordCycle = 4.5f;
    twice(E::GolfHoleState);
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
    twice(E::GolfHoleState);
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
    session.update(c, {}, KEY_A, 0, 500);
    session.begin(c, 101, 0, 600);
    session.update(c, {}, 0, 0, 2000);
    check("old turn acknowledgement", c.turns, 0);
    return failures ? 1 : 0;
}
"""


class GolfSessionReplay(unittest.TestCase):
    def test_repeated_holes_and_courses(self):
        source = (Path(__file__).resolve().parents[1] / 'source/world/golf.cpp').read_text()
        methods = source[source.index('namespace tt::world {'):source.index('void GolfSession::draw(')]
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / 'golf-session'
            subprocess.run(['c++', '-std=c++17', '-I', str(Path(__file__).resolve().parents[1] / 'source'), '-x', 'c++', '-', '-o', str(binary)],
                           input=HOST + methods + REPLAY, text=True, check=True)
            run = subprocess.run([str(binary)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stderr)


if __name__ == '__main__':
    unittest.main()
