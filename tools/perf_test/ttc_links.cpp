#include "world/door_walk.h"
#include "world/legacy_hq.h"
#include "world/place_exit.h"
#include <cassert>
#include <cmath>
#include <initializer_list>
#include <set>

namespace tt::log { void write(const char*, ...) {} }
using namespace tt::world;

static const char* data;

static void checkWalkOut(const CollisionWorld& cw, unsigned zone, const CollTrigger& t, int index) {
    char path[512], anchor[24], key[128];
    snprintf(path, sizeof(path), "%s/zones/%u.pts", data, zone);
    // CollTrigger::owner may truncate a long DNA root. Match the block prefix
    // and the exact door suffix as Place::buildingDoorPoint does.
    const char* colon = strchr(t.owner, ':');
    assert(colon);
    const size_t prefix = colon + 1 - t.owner;
    snprintf(anchor, sizeof(anchor), "/door_%d", index);
    FILE* f = fopen(path, "r");
    assert(f);
    struct Point { char name[64]; float x, y, z, h; };
    Point points[256];
    int n = 0;
    float x, y, z, h;
    while (n < 256 && fscanf(f, "%127s %f %f %f %f", key, &x, &y, &z, &h) == 5) {
        if (strncmp(key, t.owner, prefix) || strlen(key) >= sizeof(points[0].name)) continue;
        points[n] = {{}, x, y, z, h};
        strcpy(points[n++].name, key);
    }
    fclose(f);
    repairLegacyHq(points, n);
    const Point* pt = nullptr;
    for (int i = 0; i < n; ++i) {
        const char* name = points[i].name;
        if (index < 0 ? !strstr(name, "door") :
            strlen(name) > strlen(anchor) && !strcmp(name + strlen(name) - strlen(anchor), anchor)) {
            pt = &points[i];
            break;
        }
    }
    // October DD HQ data has only duplicate decal roots. Production falls
    // back to the first building point when no indexed door exists.
    if (!pt && n && strstr(t.owner, "hqDD") && strstr(points[0].name, "/__decal1__")) pt = points;
    assert(pt);
    x = pt->x;
    y = pt->y;
    z = pt->z;
    h = pt->h;
    const auto walk = exteriorDoorWalk(cw, x, y, z, h, index);
    if (zone == 8000) {
        // Simulate an early kart shop bake with its heading pointing inside.
        const auto reverse = exteriorDoorWalk(cw, x, y, z, h + 180, index);
        assert(fabsf(remainderf(reverse.heading - walk.heading, 360)) < .01f);
    }
    const float rad = walk.heading * 3.14159265f / 180;
    x += walk.endX * cosf(rad) + 6 * sinf(rad);
    y += walk.endX * sinf(rad) - 6 * cosf(rad);
    bool found;
    const float floor = cw.groundHeight(x, y, z, &found);
    assert(found);
    if (zone == 5300 && !strncmp(t.owner, "tb9:", 4)) {
        // Fungi Clown School has a raised doorstep. Follow the sloping
        // walkway instead of treating its entire descent as one step.
        float last = z;
        for (float d = 5; d > 0; d -= 1) {
            const float step = cw.groundHeight(x - d * sinf(rad), y + d * cosf(rad), last, &found);
            assert(found && fabsf(last - step) < 2);
            last = step;
        }
        assert(fabsf(last - floor) < 2);
    } else assert(fabsf(floor - z) < (index < 0 ? kFloorReach + kFloorOffset : 2));
    // Check control handoff at threshold height and the settled street level.
    for (float base : {z, floor}) {
        const Vec3 feet{x, y, base + kFloorOffset};
        for (float height : {2 * kToonRadius, 6.0f}) {
            const auto pushed = cw.slideCapsule(feet, kToonRadius, height, {});
            assert(hypotf(pushed.x - x, pushed.y - y) < .1f);
        }
        int hit;
        assert(!cw.triggersAt({x, y, feet.z + kToonRadius - .1f}, kToonRadius * 1.04f, &hit, 1));
    }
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
    const bool ttc = zone >= 2000 && zone <= 2300;
    int doors = 0, hq = 0, triggers = 0, shops = 0;
    std::set<unsigned> routes;
    for (int i = 0; i < cw.numTriggers(); i++) {
        const auto& t = cw.trigger(i);
        const Exit e = resolveExit(zone, false, t);
        if (strstr(t.owner, "linktunnel_")) {
            assert(e.kind == Exit::Tunnel);
            unsigned target = 0;
            assert(sscanf(t.owner, "linktunnel_%*[^_]_%u", &target) == 1 && target == e.targetZone);
            // The Dock and Acorn Acres can have many trigger volumes at
            // one mouth. Each route only needs one reverse-link check.
            ++triggers;
            if (!routes.insert(target).second) continue;
            CollisionWorld back;
            exterior(back, target / 100 * 100);
            bool paired = false;
            for (int j = 0; j < back.numTriggers(); ++j) {
                const auto r = resolveExit(target, false, back.trigger(j));
                paired |= r.kind == Exit::Tunnel && r.targetZone / 100 == zone / 100;
            }
            assert(paired);
        } else if (strstr(t.name, "door") && strstr(t.name, "trigger")) {
            assert(e.kind == Exit::Door);
            unsigned block = 0;
            assert(sscanf(t.owner + 2, "%u", &block) == 1 && e.targetZone == zone + 500 + block);
            CollisionWorld inside;
            char path[512];
            snprintf(path, sizeof(path), "%s/interiors/%u.ttc", data, e.targetZone);
            assert(inside.load(path));
            const bool isHq = strstr(t.owner, ttc ? "hqTT" : "hq");
            bool paired = false;
            for (int j = 0; j < inside.numTriggers(); j++) {
                const Exit r = resolveExit(e.targetZone, true, inside.trigger(j));
                if (r.kind != Exit::Door) continue;
                assert(r.targetZone == zone);
                paired |= !isHq || (e.doorIndex >= 0 && e.doorIndex == r.doorIndex);
            }
            assert(paired);
            checkWalkOut(cw, zone, t, e.doorIndex);
            hq += isHq;
            shops += e.targetZone == 1717 || e.targetZone == 1718;
            ++doors;
        } else assert(e.kind == Exit::None);
    }
    assert(hq == (zone == 6000 || zone == 8000 ? 0 : 2));
    assert(shops == (zone == 1200 ? 2 : 0));
    const size_t expected = zone == 1000 || zone == 2000 ? 4 :
                            zone == 3000 || zone == 4000 || zone == 5000 ? 3 :
                            zone == 8000 ? 1 : 2;
    assert(routes.size() == expected);
    if (ttc) assert(triggers == (zone == 2000 ? 4 : 2));
    printf("%u: %d doors (%d HQ), %zu tunnels (%d triggers)\n", zone, doors, hq, routes.size(), triggers);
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
            if (!leaving) checkWalkOut(outside, 8000, t, e.doorIndex);
            ++matches[e.doorIndex];
        }
        assert(matches[1] == 1 && matches[2] == 1);
    }
    puts("8000 and 8501: both kart shop door pairs matched");
}

int main(int argc, char** argv) {
    assert(argc == 2);
    data = argv[1];
    for (unsigned zone : {1000, 1100, 1200, 1300, 2000, 2100, 2200, 2300,
                          3000, 3100, 3200, 3300, 4000, 4100, 4200, 4300,
                          5000, 5100, 5200, 5300, 6000, 8000, 9000, 9100, 9200}) {
        CollisionWorld cw;
        exterior(cw, zone);
        check(cw, zone);
    }
    CollisionWorld fallback;
    assert(fallback.load("romfs/baked/ttc_sz.ttc"));
    check(fallback, 2000);
    checkKartShop();
}
