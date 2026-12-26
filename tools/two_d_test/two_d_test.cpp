#include <cassert>
#include <climits>
#include <cstdio>
#include "game/two_d_logic.h"

static void testCourseBounds() {
    using namespace tt::twodgame;
    Course course;
    SectionSelection sections[kMaxSections] = {};
    assert(!course.build(nullptr, 1, 1));
    assert(!course.build(sections, INT_MAX, 1));
    assert(!course.build(sections, kMaxSections, 1)); // reserve the end section
    sections[1].sectionIndex = kNumSectionTypes;
    assert(!course.build(sections, 2, 1));
    sections[1].sectionIndex = 0;
    assert(course.build(sections, 2, 4));
    assert(course.numSections == 3);

    Simulation sim;
    sim.init(&course, 3, 3.0f);
    assert(sim.cameraX() == kToonStartingPosition[0] + 3 + kCameraOffset);
    // Exercise both view limits independently of the walker's wall collisions.
    sim.init(&course, -1000, 3.0f);
    assert(sim.cameraX() == kStartSectionX + kStartWallPos[0]);
    sim.init(&course, 1000, 3.0f);
    assert(sim.cameraX() == course.endSectionX + kEndWallPos[0]);
    sim.resetPose(0);
    assert(sim.x() == kToonStartingPosition[0] && sim.z() == kToonStartingPosition[2]);
    assert(sim.cameraX() == sim.x() + kCameraOffset);
}

int main() {
    testCourseBounds();
    struct Case {
        int raw;
        float tl;
        bool comp;
    };
    Case cases[] = {
        {0, 0.0f, false},
        {5, 0.0f, false},
        {10, 50.0f, true},
        {25, 80.0f, true},
        {0, 100.0f, true},
        {-5, 0.0f, false},
        {15, 30.5f, true}
    };

    for (const auto& c : cases) {
        int score = c.raw;
        if (c.comp && c.tl > 0.0f) {
            score += tt::twodgame::victoryBonus(2000, c.tl);
        }
        int jb = tt::twodgame::jellybeans(score);
        std::printf("raw=%d tl=%.1f comp=%s -> %d\n", c.raw, c.tl, c.comp ? "True" : "False", jb);
    }
    return 0;
}
