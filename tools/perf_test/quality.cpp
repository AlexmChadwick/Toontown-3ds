#include "core/nearest.h"
#include "render/legacy_ground.h"
#include "render/quality.h"
#include "render/batch_visibility.h"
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

static void detailPressureTest() {
    tt::render::DetailPressure pressure;
    auto lateWindow = [&](unsigned place, bool expectedEligible, bool playing = true) {
        pressure.trackFrame(place, playing);
        const bool eligible = pressure.endWindow();
        assert(eligible == expectedEligible);
        return eligible && pressure.observe(8, 3);
    };

    // Enter from the picker. A load or menu midway through the next
    // window breaks the streak even if the last frame is ordinary play.
    assert(!lateWindow(0, false));
    assert(pressure.trackFrame(2000, true));
    assert(!lateWindow(2000, false));
    assert(!lateWindow(2000, true));
    assert(!pressure.trackFrame(2000, false));
    assert(!lateWindow(2000, false));
    assert(!lateWindow(2000, true));

    // Resume on a boundary. The first new FrameBegin can span sleep.
    assert(!lateWindow(2000, false, false));
    assert(!lateWindow(2000, false));
    assert(!lateWindow(2000, true));
    assert(lateWindow(2000, true));
    assert(!pressure.trackFrame(2000, false));
    assert(pressure.lateWindows == 2);
    assert(!lateWindow(2000, false));
    assert(!lateWindow(2000, true));

    // Even a return to the same zone through the picker is a new visit.
    assert(pressure.trackFrame(0, false));
    assert(pressure.lateWindows == 0);
    assert(pressure.trackFrame(2000, true));
    assert(!lateWindow(2000, false));
    assert(!lateWindow(2000, true));
    assert(lateWindow(2000, true));
    assert(pressure.trackFrame(1000, true));
    assert(pressure.lateWindows == 0);
    assert(!lateWindow(1000, false));
    assert(!lateWindow(1000, true));
    pressure = {}; // rate switch
    assert(pressure.trackFrame(1000, true));
    assert(!lateWindow(1000, false));
    assert(!lateWindow(1000, true));
    assert(lateWindow(1000, true));
}

int main() {
    legacyGroundTest();
    signFocusTest();
    detailPressureTest();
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

    // Rates and hardware are orthogonal. Never leave a low ring or a
    // no-fog courtyard on a different console or after returning to 30.
    setActiveQuality(false,true);
    const Quality fast = activeQuality();
    assert(fast.fast && !fast.constrained && fast.drawDistance == 320 && fast.lodMust == 24);
    assert(fast.lodMust < fast.lodNear && fast.lodNear < fast.lodKeep && fast.fogEnd < fast.drawDistance);
    DetailPressure pressure;
    assert(!pressure.observe(1,1) && !pressure.observe(55,5) && !pressure.observe(59,1));
    assert(!pressure.observe(52,8) && pressure.observe(57,3) && !pressure.observe(30,30));
    setActiveQuality(false,true,true);
    setPlaceFar(2000);
    assert(fogDisabled(activeQuality()) && activeQuality().constrained);
    setPlaceFar(0);
    const Quality low = activeQuality();
    assert(low.drawDistance == fast.drawDistance && low.fogEnd == fast.fogEnd);
    assert(low.lodMust == 16 && low.lodNear < fast.lodNear && low.lodKeep < fast.lodKeep);
    assert(low.detailTris() < fast.detailTris() && low.detailDraws() < fast.detailDraws());
    setActiveQuality(true,true,true);
    assert(!activeQuality().fast && !activeQuality().constrained && activeQuality().drawDistance == 740);
    setActiveQuality(false,false,true);
    assert(!activeQuality().fast && !activeQuality().constrained && activeQuality().drawDistance == 440);

    // Compare the optimized positive vertex test with all eight corners.
    struct Plane { float x, y, z, w; } planes[6]{};
    const BatchBounds box{{-4, 3, -5}, {7, 9, 4}};
    for (int n = 0; n < 8; ++n) for (int shift = -40; shift <= 40; ++shift) {
        auto& p = planes[0];
        p = {(n&1) ? .6f : -.6f, (n&2) ? .2f : -.2f, (n&4) ? .75f : -.75f, shift * .5f};
        bool visible = false;
        for (int i = 0; i < 8; ++i) {
            float x = (i&1) ? box.lo[0] : box.hi[0];
            float y = (i&2) ? box.lo[1] : box.hi[1];
            float z = (i&4) ? box.lo[2] : box.hi[2];
            visible |= p.x*x + p.y*y + p.z*z + p.w >= -.5f;
        }
        assert(batchVisible(box, planes) == visible);
    }
    planes[0] = {1,0,0,-7.5f};
    assert(batchVisible(box,planes));
    planes[5] = {1,0,0,-7.51f};
    assert(!batchVisible(box,planes));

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
