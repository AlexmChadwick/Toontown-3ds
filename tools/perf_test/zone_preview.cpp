// Run on full external bakes. Compare a normal load to validated metadata
// transferred from another thread while the previous zone remains live.
#include "world/zone.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <thread>
#include <initializer_list>

namespace tt::log { void write(const char*, ...) {} }

int main(int argc, char** argv) {
    using tt::world::Zone;
    assert(argc >= 3);
    tt::render::setActiveQuality(false);
    Zone::Metadata warm;
    Zone world;
    assert(!warm.prepare(nullptr) && !warm.matches(nullptr));
    assert(warm.prepare(argv[1]) && !warm.matches(argv[2]));
    assert(world.load(argv[2], &warm));
    assert(warm.matches(argv[1])); // a relocation cannot publish the wrong zone
    assert(!warm.prepare("/dev/null") && !warm.matches(argv[1]));
    for (int i = 1; i < argc; ++i) {
        const int previous = world.branchZone();
        std::thread worker([&] { assert(warm.prepare(argv[i])); });
        Zone reference;
        assert(reference.load(argv[i]));
        assert(world.branchZone() == previous && world.collision().loaded());
        worker.join();
        assert(warm.matches(argv[i]));
        assert(world.load(argv[i], &warm) && !warm.matches(argv[i]));
        assert(world.version() == reference.version() && world.branchZone() == reference.branchZone());
        assert(world.numChunks() == reference.numChunks() && world.numTriggers() == reference.numTriggers());
        assert(world.collision().loaded() && world.collision().numTris() == reference.collision().numTris());
        assert(world.collision().numCaps() == reference.collision().numCaps());
        assert(!std::memcmp(world.boundsMin(), reference.boundsMin(), 3 * sizeof(float)));
        assert(!std::memcmp(world.boundsMax(), reference.boundsMax(), 3 * sizeof(float)));
        for (int t = 0; t < world.numTriggers(); ++t)
            assert(!std::memcmp(world.trigger(t), reference.trigger(t), sizeof(Zone::Trigger)));
        for (int y = -200; y <= 200; y += 20)
            for (int x = -200; x <= 200; x += 20) {
                assert(world.cellAt({float(x), float(y), 4.0f}) ==
                       reference.cellAt({float(x), float(y), 4.0f}));
                for (float z : {-5.0f, 4.0f, 150.0f}) {
                    bool a = false, b = false;
                    const auto first = world.collision().groundHeight(x, y, z, &a);
                    const auto second = reference.collision().groundHeight(x, y, z, &b);
                    assert(a == b && first == second);
                }
            }
    }
    std::printf("Zone metadata handoff: %d zones and 441 floor samples per zone passed\n", argc - 1);
}
