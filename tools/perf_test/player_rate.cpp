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

static void cameraRange(const CollisionWorld& world, int hz) {
    Player p;
    p.setCollision(&world);
    p.reset(27.606f, 27.823f, 4, 135);
    Input turn{};
    turn.held = KEY_L;
    bool close = false, clear = false;
    for (int i = 0; i < hz * 3; ++i) {
        p.update(turn, 1.f / hz);
        const auto eye = p.cameraEye();
        const float planar = std::hypot(eye.x - p.x(), eye.y - p.y());
        const float range = std::hypot(planar, eye.z - (p.z() + p.cameraHeight()));
        assert(near(p.cameraDistance(), range));
        close |= range > 1.f && range <= 2.5f;
        clear |= range > 2.5f;
    }
    assert(close && clear);

    // A scripted lens can look far past the head or just ahead of the eye.
    p.setCollision(nullptr);
    p.reset(1, 2, 0, 0);
    p.setDisguised(true, 7);
    p.overrideCamera(FVec3_New(1, .75f, 7), FVec3_New(1, 20, 7));
    assert(near(p.cameraDistance(), 1.25f));
    p.overrideCameraCollide(FVec3_New(1, -1, 11), FVec3_New(1, 0, 11));
    assert(near(p.cameraDistance(), 5));
    assert(near(p.cameraTarget().y, 0) && near(p.cameraTarget().z, 11));
}

// Sample both approaches independently of frame rate, including wall
// pressure that lifts the eye off the controller's intended orbit.
static void doorOrbit(const CollisionWorld& world) {
    Player p;
    p.setCollision(&world);
    unsigned close = 0, total = 0;
    for (float side : {-1.f, 1.f}) {
        for (int step = 1; step <= 100; ++step) {
            const float offset = side * .1f * step;
            for (int angle = 0; angle < 360; angle += 4) {
                p.reset(31.006f + offset, 31.223f + offset, 4, angle);
                const auto eye = p.cameraEye();
                const float range = std::hypot(std::hypot(eye.x - p.x(), eye.y - p.y()),
                                               eye.z - p.z() - p.cameraHeight());
                assert(near(range, p.cameraDistance()));
                assert((range <= 2.5f) == (p.cameraDistance() <= 2.5f));
                close += range <= 2.5f;
                ++total;
            }
        }
    }
    assert(close && close < total);
    std::printf("TTC door orbit: %u/%u inside 2.5 units\n", close, total);
}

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

static void sadWalk(int hz) {
    Player p;
    p.reset(0, 0, 0, 0);
    const float dt = 1.f / hz;
    auto check = [&](ToonAnim motion, ToonAnim clip, float rate) {
        float actual;
        const auto gait = p.animState(&actual);
        assert(gait == motion);
        assert(Player::sadGait(gait, &actual) == clip && near(actual, rate));
    };
    Input in{};
    in.down = KEY_A;
    p.update(in, dt, true);
    assert(!p.airborne() && !p.moving());
    check(kAnimNeutral, kAnimSadNeutral, 1);
    in.down = 0;
    in.pad.dy = 150;
    for (int i = 0; i < hz; ++i) p.update(in, dt, true);
    assert(near(p.y(), 6));
    check(kAnimWalk, kAnimSadWalk, 1.2f);
    in.pad.dy = -150;
    for (int i = 0; i < hz; ++i) p.update(in, dt, true);
    assert(near(p.y(), 3.5f));
    check(kAnimWalk, kAnimSadWalk, -1);
    in.pad.dy = 0;
    in.pad.dx = 150;
    for (int i = 0; i < hz; ++i) p.update(in, dt, true);
    assert(near(p.headingDeg(), -33));
    check(kAnimWalk, kAnimSadWalk, 1.2f);

    // Heal while moving. No reset or release of the pad is needed.
    p.setHeading(0);
    in.pad.dx = 0;
    in.pad.dy = 150;
    p.update(in, dt, true);
    const float y = p.y();
    p.update(in, dt, false);
    float rate;
    assert(p.animState(&rate) == kAnimRun && near(rate, 1) && near(p.y() - y, 20 * dt));
    assert(Player::sadGait(kAnimRun, &rate) == kAnimSadWalk && near(rate, 1.2f));
    in.down = KEY_A;
    p.update(in, dt, false);
    assert(p.airborne());
    // A subsequent loss of Laff preserves the current jump and non-ground clips.
    p.update(in, dt, true);
    check(kAnimJumpIdle, kAnimJumpIdle, 1);
    rate = 1;
    assert(Player::sadGait(kAnimSwim, &rate) == kAnimSwim && near(rate, 1));
}

static void door(const CollisionWorld& world, int index, bool sad) {
    // Approach the door along its normal until the wall holds the feet still.
    const float sign = index ? -1.f : 1.f;
    Player slow, fast;
    Input in{};
    in.pad.dy = 150;
    for (Player* p : {&slow, &fast}) {
        p->setCollision(&world);
        p->reset(31.006f - sign * 12, 31.223f - sign * 12, 4, index ? 135 : -45);
    }
    for (int frame = 0; frame < (sad ? 120 : 30); ++frame) {
        slow.update(in, 1.f / 30, sad);
        fast.update(in, 1.f / 60, sad);
        // Both probes start at the same feet and must reach equally far.
        assert(near(slow.probeX(), fast.probeX()) && near(slow.probeY(), fast.probeY()));
        fast.update(in, 1.f / 60, sad);
        assert(near(slow.x(), fast.x()) && near(slow.y(), fast.y()));
    }
    for (Player* p : {&slow, &fast}) {
        const Vec3 probe{p->probeX(), p->probeY(), p->z() + kToonRadius - .1f};
        const float reach = (sad ? 6.f : 20.f) / 30 * .70710678f;
        assert(near((probe.x - p->x()) * sign, reach));
        assert(near((probe.y - p->y()) * sign, reach));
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
    doorOrbit(world);
    for (int hz : {30, 60}) {
        cameraRange(world, hz);
        speed(hz, 1, false, 20);
        speed(hz, -1, false, -10);
        speed(hz, 1, true, 6);
        speed(hz, -1, true, -2.5f);
        sadWalk(hz);
        const float peak = jump(hz, &world);
        assert(near(peak, jump(hz, nullptr)));
        std::printf("%d Hz jump apex %.4f\n", hz, peak);
    }
    for (bool sad : {false, true}) {
        door(world, 0, sad);
        door(world, 1, sad);
    }
    std::puts("PASS 30/60 Hz camera range, player speed, zero Laff and recovery, jump, walls and both TTC HQ triggers");
}
