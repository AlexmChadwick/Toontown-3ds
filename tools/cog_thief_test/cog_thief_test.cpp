#include <cassert>
#include <cmath>
#include <cstdio>
#include "game/cog_thief_logic.h"

int main() {
    constexpr float dt = 1.0f / 30;
    tt::cogthief::Simulation slow, fast;
    slow.init(0);
    fast.init(0);
    slow.throwPie(0, 0, 0);
    fast.throwPie(0, 0, 0);
    for (int i = 0; i < 60 && slow.pie.active; ++i) {
        slow.updatePie((i + 1) * dt);
        fast.updatePie((2 * i + 1) * dt / 2);
        fast.updatePie((2 * i + 2) * dt / 2);
        assert(slow.pie.active == fast.pie.active);
        if (slow.pie.active) {
            assert(std::fabs(slow.pie.pos.z - fast.pie.pos.z) < .0001f);
            assert(std::fabs(slow.pie.pos.y - fast.pie.pos.y) < .0001f);
        }
    }
    assert(!slow.pie.active);
    slow.init(1);
    slow.throwPie(0, 0, 0);
    slow.cogs[0].pos = slow.pie.pos;
    slow.updatePie(.666f);
    assert(!slow.pieTouches(0));
    slow.updatePie(tt::cogthief::kPieRelease);
    assert(slow.pieTouches(0));
    slow.updatePie(tt::cogthief::kPieRelease + .25f);
    assert(std::fabs(slow.pie.pos.x - .52f) < .001f);
    assert(std::fabs(slow.pie.pos.y - 15.97f) < .001f);
    assert(std::fabs(slow.pie.pos.z - 3.64f) < .001f);
    float times[] = {0.0f, 10.0f, 25.5f, 45.0f, 59.9f, 60.0f};
    int stolens[] = {0, 1, 4};
    for (float t : times) {
        for (int stolen : stolens) {
            int res = tt::cogthief::evaluateFinalScore(t, stolen);
            std::printf("t=%.1f stolen=%d -> %d\n", t, stolen, res);
        }
    }
    return 0;
}
