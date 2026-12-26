#include <cstdio>
#include <cassert>
#include <climits>
#include "game/race_camera.h"

static void testBoardCamera() {
    using namespace tt::racegame;
    int positions[kNumLanes] = {};
    float view[6];
    for (int lane = 0; lane < kNumLanes; ++lane) {
        for (int own = 0; own <= kNumberToWin; ++own) {
            for (int other = 0; other <= kNumberToWin; ++other) {
                for (int& position : positions) position = other;
                positions[lane] = own;
                boardCamera(positions, kNumLanes, lane, view);
                for (float v : view) assert(std::isfinite(v));
                assert(view[2] >= 10.0f && view[2] < 23.0f);
                assert(view[0] != view[3] || view[1] != view[4]);
                const auto& target = kLanePosHpr[lane][std::min(own, kNumberToWin - 6)];
                for (int i = 0; i < 3; ++i) assert(view[i + 3] == target[i]);
            }
        }
    }
    positions[0] = INT_MIN;
    positions[1] = INT_MAX;
    boardCamera(positions, INT_MAX, -1, view);
    const auto& finish = kLanePosHpr[1][kNumberToWin];
    // The compiler can fuse the multiply and add in the camera calculation.
    for (int axis = 0; axis < 2; ++axis) {
        const double expected = finish[axis] + 0.8 * (finish[axis] - kLanePosHpr[0][0][axis]);
        assert(std::fabs(view[axis] - expected) < 1e-5);
    }
    assert(view[2] == finish[2] + 10.0f);
    boardCamera(positions, 0, kNumLanes, view);
    assert(view[2] == kLanePosHpr[0][4][2] + 22.0f);
}

int main() {
    testBoardCamera();
    // Scenario 1: Solo run to finish
    tt::racegame::Simulation g1;
    g1.init(1);
    g1.setChance(0, 7, 23); // chance at pos 7 with 4 jellybeans
    int choices1[4] = {4, 3, 4, 3};
    for (int c : choices1) {
        int ch[4] = {c, 0, 0, 0};
        int rewards[4];
        bool won = g1.processChoices(ch, rewards);
        std::printf("solo turn(c=%d): pos=%d won=%s\n", c, g1.positions[0], won ? "True" : "False");
    }
    std::printf("solo final score: %d\n", g1.scores[0]);

    // Scenario 2: Two players, conflicting choices cancel out
    tt::racegame::Simulation g2;
    g2.init(2);
    int ch1[4] = {3, 3, 0, 0};
    int r1[4];
    g2.processChoices(ch1, r1);
    std::printf("p2 turn 1 (conflict): p1=%d p2=%d\n", g2.positions[0], g2.positions[1]);

    int ch2[4] = {4, 2, 0, 0};
    int r2[4];
    g2.processChoices(ch2, r2);
    std::printf("p2 turn 2 (unique): p1=%d p2=%d\n", g2.positions[0], g2.positions[1]);

    return 0;
}
