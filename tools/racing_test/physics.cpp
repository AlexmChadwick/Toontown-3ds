#include "world/racing_logic.h"
#include <cassert>
#include <cmath>
#include <cstdio>
int main() {
    constexpr float dt = 1.0f / 30;
    tt::racing::Vehicle a, b;
    for (int i = 0; i < 30; ++i) {
        a.alignToGround(2, -.25f, dt);
        a.fall(dt);
        for (int j = 0; j < 2; ++j) {
            b.alignToGround(2, -.25f, dt / 2);
            b.fall(dt / 2);
        }
        assert(a.roll == b.roll && a.pitch == b.pitch);
        assert(std::fabs(a.position.z - b.position.z) < .0001f);
    }
    assert(a.roll == 60 && a.pitch == 7.5f);
    a.alignToGround(-2, 2, 3 * dt);
    assert(a.roll == 58 && a.pitch == 6.5f);
    for (int scenario = 0; scenario < 6; ++scenario) {
        tt::racing::Vehicle kart;
        kart.stopped = scenario == 5;
        kart.surface = scenario == 2 ? tt::racing::Surface::Ice : tt::racing::Surface::Gravel;
        kart.turbo = scenario == 3;
        for (int frame = 0; frame < 300; ++frame) {
            kart.update(1.0f / 30, scenario == 1 || scenario == 2 ? .6f : 0,
                        scenario == 4 ? -1 : 1);
        }
        std::printf("%d %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f\n", scenario, kart.position.x,
                    kart.position.y, kart.position.z, kart.velocity.x, kart.velocity.y,
                    kart.velocity.z, kart.heading, kart.lean);
    }
}
