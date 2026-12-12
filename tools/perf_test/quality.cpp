#include "core/nearest.h"
#include "render/legacy_ground.h"
#include "render/quality.h"
#include "world/sign_focus.h"

#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>

static void legacyGroundTest() {
    using tt::render::legacyGround;
    assert(legacyGround(1000, 64, 64, 4, "grassDD"));
    assert(legacyGround(2000, 64, 64, 4, "grassTT"));
    assert(legacyGround(2000, 64, 64, 4, "trollly_pave_tile"));
    assert(legacyGround(3000, 128, 128, 5, "cobblestone_blue"));
    assert(legacyGround(4000, 128, 128, 5, "cobblestone_pink"));
    assert(legacyGround(9000, 128, 128, 5, "cobblestone_purple"));
    assert(!legacyGround(3100, 128, 128, 5, "cobblestone_blue"));
    assert(!legacyGround(1000, 64, 64, 4, "grassTT"));
    assert(!legacyGround(2000, 64, 64, 4, "grassTT_extra"));
    assert(!legacyGround(2000, 64, 64, 1, "grassTT"));
    assert(!legacyGround(2000, 64, 32, 4, "grassTT"));
    assert(!legacyGround(2000, 128, 128, 5, "grassTT"));
}

static void signFocusTest() {
    struct Model {
        float bias = 0;
        int changes = 0, restores = 0;
        void setSignLodBias(float value) { bias = value; ++changes; }
        void applyAnisoLodBias() { ++restores; }
    } models[4];
    bool resident[] = {true, true, true, false};
    tt::world::SignFocus focus;
    focus.update({{0, 1}}, resident, models);
    assert(models[0].bias == -1 && models[1].bias == -1);
    focus.update({{1, 0}}, resident, models);
    assert(models[0].changes == 1 && models[1].changes == 1);
    focus.update({{2, 3}}, resident, models);
    assert(models[0].bias == 0 && models[1].bias == 0);
    assert(models[0].restores == 1 && models[1].restores == 1);
    assert(models[2].bias == -1 && models[3].changes == 0);
    // A later publication still gets the current selection.
    assert(focus.contains(3));
    focus.apply(models[3], true);
    resident[3] = true;
    focus.update({{3, -1}}, resident, models);
    assert(models[2].bias == 0 && models[3].bias == -1 && models[3].changes == 1);
    focus.update({}, resident, models);
    assert(!focus.contains(-1) && models[3].bias == 0 && models[3].restores == 1);
}

int main() {
    legacyGroundTest();
    signFocusTest();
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
