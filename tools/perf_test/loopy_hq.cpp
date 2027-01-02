// Pose 4 of tools/fidelity/poses/oldperf_hq.txt, using the installed Loopy Lane.
#include "world/zone.h"
#include <cassert>
#include <cstdio>

namespace tt::log { void write(const char*, ...) {} }

int main(int argc, char** argv) {
    assert(argc == 2);
    tt::render::setActiveQuality(false);
    tt::world::Zone zone;
    assert(zone.load(argv[1]));
    zone.setRetainBudget(2u << 20, 6u << 20);
    zone.setCamera({-385, 107, 6}, {-385, 88, 5});
    const tt::world::Vec3 feet{-385, 99, 0};
    auto tick = [&]() {
        assert(zone.update(feet));
        zone.completeLoads();
    };
    for (int i = 0; i < 120; ++i) tick();
    assert(zone.currentZone() == 2216 && !zone.loading());
    // In the tested 2200.tz, PVS member 2231 (chunk 30) has no mesh at
    // either detail. It is behind the camera. Force pressure through the
    // host retain path, which shares eligibility with device headroom.
    const int empty = 30;
    assert(zone.chunkLod(empty) >= 0);
    const auto draws = zone.drawCalls();
    assert(draws > 0);
    zone.setRetainBudget(1, 1);
    for (int i = 0; i < 120; ++i) {
        tick();
        assert(zone.chunkLod(empty) >= 0);
        assert(zone.drawCalls() == draws);
    }
    std::printf("Loopy HQ: empty PVS marker retained for 120 pressure ticks, %u draws\n", draws);
}
