#include "core/nearest.h"
#include "render/quality.h"

#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>

int main() {
    using namespace tt::render;
    assert(!baseQuality().new3ds);
    for (bool isNew : {false, true, false}) {
        setActiveQuality(isNew);
        const auto q = baseQuality();
        assert(q.new3ds == isNew && !std::strcmp(q.cogLod(), isNew ? "full" : "low"));
        assert(q.drawDistance == (isNew ? 740 : 440) && q.lodNear == (isNew ? 260 : 160));
        assert(q.fogStart < q.fogEnd && q.fogEnd <= q.drawDistance && q.drawDistance < q.farPlane);
        setPlaceFar(3000);
        assert(fogDisabled(activeQuality()) && activeQuality().drawDistance == 3000);
        assert(baseQuality().drawDistance == q.drawDistance);
        assert(!std::strcmp(q.cogLod(), activeQuality().cogLod()));
        setPlaceFar(0);
        assert(!fogDisabled(activeQuality()) && activeQuality().drawDistance == q.drawDistance);
        std::printf("%s: %s draw %.0f lod %.0f fog %.0f..%.0f; override restored\n",
                    isNew ? "New" : "Old", q.cogLod(), q.drawDistance, q.lodNear, q.fogStart, q.fogEnd);
    }

    int out[8];
    const float cutoff = baseQuality().drawDistance * baseQuality().drawDistance;
    tt::nearestIndices(96, [](int i) { return i != 95; },
                       [](int i) { return float((95 - i) / 2); }, cutoff, out);
    const int expected[] = {94, 92, 93, 90, 91, 88, 89, 86};
    for (int i = 0; i < 8; i++) assert(out[i] == expected[i]);
    tt::nearestIndices(96, [](int) { return true; }, [=](int) { return cutoff; }, cutoff, out);
    for (int i : out) assert(i == -1);
    std::puts("nearest eight: stable ties, inactive slot and strict cutoff checked");
}
