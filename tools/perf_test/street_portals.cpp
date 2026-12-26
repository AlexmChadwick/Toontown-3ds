// Replay the street side of every link using the installed collision and anchors.
#include "world/place_exit.h"
#include "world/place_points.h"
#include "world/tunnel_view.h"
#include "world/zone.h"
#include <algorithm>
#include <cassert>

namespace tt::render { class Renderer {}; }
namespace tt::log { void write(const char*, ...) {} }

using namespace tt::world;

static void replay(Zone& zone, const PlacePoints::Point& origin) {
    const auto view = tunnelView(origin.x, origin.y, origin.z, origin.h);
    const float dx = (view.eye.x - origin.x) / 20;
    const float dy = (view.eye.y - origin.y) / 20;
    assert(std::abs(std::hypot(dx, dy) - 1) < .001f);
    assert(std::abs(view.eye.z - view.target.z - 10) < .001f);
    const auto feet = [&](float d) {
        return Vec3{origin.x + dx*d, origin.y + dy*d, origin.z + kFloorOffset};
    };
    const int mouth = zone.cellAt(feet(5));
    assert(mouth >= 0);
    zone.setCamera(view.eye, view.target);
    // Stop at the first uncovered frame, before optional upgrades finish.
    for (int frame = 0; frame < 3000; ++frame) {
        assert(zone.update(feet(5)));
        zone.completeLoads();
        if (!zone.cardPending()) break;
    }
    assert(!zone.cardPending());
    tt::render::Renderer renderer;
    // The straight leg reaches six units inside. Some tunnels have no
    // tagged floor there. Keep the mouth's interest and geometry throughout.
    for (float d : {5.f, 0.f, -6.f, 0.f, 5.f}) {
        assert(zone.update(feet(d)));
        assert(zone.currentCell() == mouth);
        uint16_t ids[Zone::kMaxChunks + 1];
        const int count = zone.visibleZones(ids, Zone::kMaxChunks + 1);
        assert(count > 1 && count <= Zone::kMaxChunks + 1);
        for (auto id : {zone.branchZone(), zone.currentZone()})
            assert(std::find(ids, ids + count, id) != ids + count);
        zone.draw(renderer, view.eye, tt::render::activeQuality().drawDistance);
        char plan[4096], key[32];
        zone.describePlan(plan, sizeof(plan));
        snprintf(key, sizeof(key), " %d:", mouth);
        const char* chunk = strstr(plan, key);
        assert(chunk && chunk[strlen(key)+3] == '*');
        assert(zone.triangles() && zone.triangles() <= Zone::kTriangleBudget);
        assert(zone.drawCalls() && zone.drawCalls() <= 150);
        zone.completeLoads();
    }
}

int main(int argc, char** argv) {
    assert(argc == 2);
    constexpr unsigned streets[] = {1100,1200,1300,2100,2200,2300,3100,3200,3300,
                                    4100,4200,4300,5100,5200,5300,9100,9200};
    for (unsigned street : streets) {
        char path[512];
        snprintf(path, sizeof(path), "%s/%u.pts", argv[1], street);
        PlacePoints points;
        FILE* f = fopen(path, "r");
        assert(f);
        points.read(f);
        fclose(f);
        snprintf(path, sizeof(path), "%s/%u.tz", argv[1], street);
        for (int mode = 0; mode < 4; ++mode) {
            tt::render::setActiveQuality(mode == 3, mode == 1 || mode == 2, mode == 2);
            Zone zone;
            assert(zone.load(path) && zone.branchZone() == street);
            zone.setRetainBudget((mode == 3 ? 3u : 2u) << 20, (mode == 3 ? 7u : 6u) << 20);
            const auto& cw = zone.collision();
            unsigned first = 0, links = 0;
            for (int i = 0; i < cw.numTriggers(); ++i) {
                const auto& trigger = cw.trigger(i);
                if (!tunnelTrigger(trigger)) continue;
                const auto exit = resolveExit(street, false, trigger);
                assert(exit.kind == Exit::Tunnel && exit.targetZone && exit.targetZone != first);
                if (!links++) first = exit.targetZone;
                char key[64];
                snprintf(key, sizeof(key), "%s_origin", trigger.owner);
                const auto* origin = points.find(key);
                assert(origin);
                replay(zone, *origin);
            }
            assert(links == 2);
        }
    }
    puts("17 streets, 34 tunnel mouths, four quality profiles passed");
}
