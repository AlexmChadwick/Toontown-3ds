// Exercise the production controller at both display rates, including
// wall contacts at the two indexed Toon HQ doors in the installed TTC.
#include "world/player.h"
#include "world/place_exit.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdlib>
#include <cstring>

using namespace tt::world;

static bool near(float a, float b) { return std::fabs(a - b) < 0.0002f; }

static void speed(int hz, int direction, bool slow, float expected) {
    Player p;
    p.reset(0, 0, 0, 0);
    Input in{};
    in.pad.dy = 150 * direction;
    if (slow) in.held = KEY_B;
    for (int i = 0; i < hz; ++i) {
        const float start = p.y();
        p.update(in, 1.f / hz);
        assert(near(p.probeY() - start, expected / 30));
        assert(near(p.x(), 0) && near(p.probeX(), 0));
    }
    assert(near(p.y(), expected));
    p.update(in, 0);
    assert(near(p.probeY(), p.y()));
}

static float jump(int hz, const CollisionWorld* world) {
    Player p;
    p.setCollision(world);
    const float base = world ? 4.f : 0.f;
    p.reset(31.6f, 15.5f, base, 0);
    float peak = 0;
    for (int i = 1; i <= hz; ++i) {
        Input in{};
        if (i == 1) in.down = KEY_A;
        p.update(in, 1.f / hz);
        // The original 30 Hz velocity-first integrator at equal elapsed times.
        const float t = float(i) / hz;
        const float expected = std::max(0.f, t * (24.f - 0.5f * 64.348f * (t + 1.f / 30)));
        assert(near(p.z() - base, expected) && near(p.groundZ(), base));
        assert(p.airborne() == (expected > 0));
        peak = std::max(peak, p.z() - base);
    }
    return peak;
}

static void door(const CollisionWorld& world, int index) {
    // Approach the door along its normal until the wall holds the feet still.
    const float sign = index ? -1.f : 1.f;
    Player slow, fast;
    Input in{};
    in.pad.dy = 150;
    for (Player* p : {&slow, &fast}) {
        p->setCollision(&world);
        p->reset(31.006f - sign * 12, 31.223f - sign * 12, 4, index ? 135 : -45);
    }
    for (int frame = 0; frame < 30; ++frame) {
        slow.update(in, 1.f / 30);
        fast.update(in, 1.f / 60);
        // Both probes start at the same feet and must reach equally far.
        assert(near(slow.probeX(), fast.probeX()) && near(slow.probeY(), fast.probeY()));
        fast.update(in, 1.f / 60);
        assert(near(slow.x(), fast.x()) && near(slow.y(), fast.y()));
    }
    for (Player* p : {&slow, &fast}) {
        const Vec3 probe{p->probeX(), p->probeY(), p->z() + kToonRadius - .1f};
        assert(near((probe.x - p->x()) * sign, 20.f / 30 * .70710678f));
        assert(near((probe.y - p->y()) * sign, 20.f / 30 * .70710678f));
        // main.cpp discards the unpushed probe if a wall intervenes.
        const float z = p->z() + kToonRadius;
        float hit = 1;
        assert(!world.cameraRaycast({p->x(), p->y(), z}, {probe.x, probe.y, z}, &hit) || hit >= .98f);
        int hits[8];
        const int count = world.triggersAt(probe, kToonRadius * 1.04f, hits, 8);
        assert(count == 1);
        const auto exit = resolveExit(2000, false, world.trigger(hits[0]));
        assert(exit.kind == Exit::Door && exit.targetZone == 2520 && exit.doorIndex == index);
    }
}

int main() {
    const char* data = std::getenv("TT_DATA");
    if (!data || !*data) data = "sdmc-out/3ds/toontown3ds/data";
    char path[1024];
    std::snprintf(path, sizeof(path), "%s/zones/2000.tz", data);
    FILE* file = std::fopen(path, "rb");
    uint32_t header[16];
    assert(file && std::fread(header, sizeof(header), 1, file) == 1);
    assert(!std::memcmp(header, "TZ01", 4) && header[2] == 2000);
    CollisionWorld world;
    assert(world.loadFrom(file, header[11], header[12], path));
    std::fclose(file);
    for (int hz : {30, 60}) {
        speed(hz, 1, false, 20);
        speed(hz, -1, false, -10);
        speed(hz, 1, true, 6);
        speed(hz, -1, true, -2.5f);
        const float peak = jump(hz, &world);
        assert(near(peak, jump(hz, nullptr)));
        std::printf("%d Hz jump apex %.4f\n", hz, peak);
    }
    door(world, 0);
    door(world, 1);
    std::puts("PASS 30/60 Hz player speed, jump, wall and both TTC HQ trigger probes");
}
