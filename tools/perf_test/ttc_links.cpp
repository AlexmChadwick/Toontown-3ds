#include "world/place_exit.h"
#include <cassert>
#include <cmath>
#include <initializer_list>

namespace tt::log { void write(const char*, ...) {} }
using namespace tt::world;

static const char* data;

static void checkWalkOut(const CollisionWorld& cw, unsigned zone, const CollTrigger& t, int index) {
    char path[512], anchor[80], key[80];
    snprintf(path, sizeof(path), "%s/zones/%u.pts", data, zone);
    snprintf(anchor, sizeof(anchor), "%s/door_%d", t.owner, index);
    FILE* f = fopen(path, "r");
    float x, y, z, h;
    assert(f);
    do {
        assert(fscanf(f, "%79s %f %f %f %f", key, &x, &y, &z, &h) == 5);
    } while (strcmp(key, anchor));
    fclose(f);
    const float rad = h * 3.14159265f / 180;
    x += -1.5f * cosf(rad) + 6 * sinf(rad);
    y += -1.5f * sinf(rad) - 6 * cosf(rad);
    bool found;
    const float floor = cw.groundHeight(x, y, z, &found);
    assert(found && fabsf(floor - z) < 2);
    const Vec3 feet{x, y, floor + kFloorOffset};
    const auto pushed = cw.slideCapsule(feet, kToonRadius, 6, {});
    assert(hypotf(pushed.x - x, pushed.y - y) < .1f);
    int hit;
    assert(!cw.triggersAt({x, y, feet.z + kToonRadius - .1f}, kToonRadius * 1.04f, &hit, 1));
}

static void exterior(CollisionWorld& cw, unsigned zone) {
    char path[512];
    snprintf(path, sizeof(path), "%s/zones/%u.tz", data, zone);
    FILE* f = fopen(path, "rb");
    uint32_t header[16];
    assert(f && fread(header, sizeof(header), 1, f) == 1);
    assert(!memcmp(header, "TZ01", 4) && header[2] == zone);
    assert(cw.loadFrom(f, header[11], header[12], path));
    fclose(f);
}

static void check(const CollisionWorld& cw, unsigned zone) {
    int doors = 0, hq = 0, tunnels = 0;
    for (int i = 0; i < cw.numTriggers(); i++) {
        const auto& t = cw.trigger(i);
        const Exit e = resolveExit(zone, false, t);
        if (strstr(t.owner, "linktunnel_")) {
            assert(e.kind == Exit::Tunnel);
            unsigned target = 0;
            assert(sscanf(t.owner, "linktunnel_%*[^_]_%u", &target) == 1 && target == e.targetZone);
            CollisionWorld back;
            exterior(back, target / 100 * 100);
            bool paired = false;
            for (int j = 0; j < back.numTriggers(); ++j) {
                const auto r = resolveExit(target, false, back.trigger(j));
                paired |= r.kind == Exit::Tunnel && r.targetZone / 100 == zone / 100;
            }
            assert(paired);
            ++tunnels;
        } else if (strstr(t.name, "door") && strstr(t.name, "trigger")) {
            assert(e.kind == Exit::Door);
            unsigned block = 0;
            assert(sscanf(t.owner + 2, "%u", &block) == 1 && e.targetZone == zone + 500 + block);
            CollisionWorld inside;
            char path[512];
            snprintf(path, sizeof(path), "%s/interiors/%u.ttc", data, e.targetZone);
            assert(inside.load(path));
            const bool isHq = strstr(t.owner, "hqTT");
            bool paired = false;
            for (int j = 0; j < inside.numTriggers(); j++) {
                const Exit r = resolveExit(e.targetZone, true, inside.trigger(j));
                if (r.kind != Exit::Door) continue;
                assert(r.targetZone == zone);
                paired |= !isHq || (e.doorIndex >= 0 && e.doorIndex == r.doorIndex);
            }
            assert(paired);
            if (isHq) checkWalkOut(cw, zone, t, e.doorIndex);
            hq += isHq;
            ++doors;
        } else assert(e.kind == Exit::None);
    }
    assert(hq == 2 && tunnels == (zone == 2000 ? 4 : 2));
    printf("%u: %d doors (%d HQ), %d tunnels\n", zone, doors, hq, tunnels);
}

static void checkKartShop() {
    CollisionWorld outside, inside;
    exterior(outside, 8000);
    char path[512];
    snprintf(path, sizeof(path), "%s/interiors/8501.ttc", data);
    assert(inside.load(path));
    for (auto* cw : {&outside, &inside}) {
        const bool leaving = cw == &inside;
        int matches[3] = {};
        for (int i = 0; i < cw->numTriggers(); ++i) {
            const auto& t = cw->trigger(i);
            const Exit e = resolveExit(leaving ? 8501 : 8000, leaving, t);
            if (e.kind != Exit::Door) continue;
            assert(e.targetZone == (leaving ? 8000u : 8501u));
            assert(e.doorIndex == 1 || e.doorIndex == 2);
            assert(!strcmp(t.name, e.doorIndex == 1 ? "door_trigger_1" : "door_trigger_2"));
            if (leaving) {
                assert(!strcmp(e.name, e.doorIndex == 1 ? "door_origin_1" : "door_origin_2"));
                // Standard interiors put the block number in the same suffix.
                assert(resolveExit(2600 + e.doorIndex, true, t).doorIndex == -1);
            }
            ++matches[e.doorIndex];
        }
        assert(matches[1] == 1 && matches[2] == 1);
    }
    puts("8000 and 8501: both kart shop door pairs matched");
}

int main(int argc, char** argv) {
    assert(argc == 2);
    data = argv[1];
    for (unsigned zone : {2000, 2100, 2200, 2300}) {
        CollisionWorld cw;
        exterior(cw, zone);
        check(cw, zone);
    }
    CollisionWorld fallback;
    assert(fallback.load("romfs/baked/ttc_sz.ttc"));
    check(fallback, 2000);
    checkKartShop();
}
