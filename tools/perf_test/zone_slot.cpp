#include "world/zone_slot.h"
#include <cassert>

struct Slot {
    bool active = false;
    uint32_t doId = 0;
};

int main() {
    Slot actors[3] = {};
    using tt::world::zoneSlot;
    for (unsigned id = 1; id <= 3; ++id) {
        auto* slot = zoneSlot(actors, id);
        assert(slot == &actors[id - 1]);
        *slot = {true, id};
    }
    assert(!zoneSlot(actors, 4));
    assert(zoneSlot(actors, 2) == &actors[1]);
    actors[0].active = false;
    for (int i = 0; i < 100; ++i) {
        assert(zoneSlot(actors, 2) == &actors[1]);
        assert(zoneSlot(actors, 3) == &actors[2]);
    }
    assert(zoneSlot(actors, 4) == &actors[0]);
}
