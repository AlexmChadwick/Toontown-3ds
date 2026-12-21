// Walk both directions with production Player and CollisionWorld. The dynamic
// floor callback uses the actual pier floors held at their docked pitch.
#include "world/boat_sample.h"
#include "world/player.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <initializer_list>

using namespace tt::world;

namespace {
int queries = 0;

bool pierFloor(void* context, float x, float y, float z, float* top) {
    ++queries;
    bool found = false;
    *top = static_cast<CollisionWorld*>(context)->groundHeight(x, y, z, &found);
    return found;
}

void ride(CollisionWorld& deck, CollisionWorld& dock, CollisionWorld& piers, int hz, bool east) {
    Player p;
    const float dt = 1.0f / hz;
    const float* start = east ? kBoatWE[kBoatWECount - 1] : kBoatEW[kBoatEWCount - 1];
    DynamicSolids dyn{pierFloor, nullptr, nullptr, &piers};
    p.setCollision(&dock);
    p.setDynamic(&dyn);
    p.setPlatform(&deck, start[0], start[1], start[2], start[3]);
    p.reset(east ? -108.0f : 58.0f, east ? -7.5f : 12.14f, 6.0f, east ? -90.0f : 90.0f);
    Input walk{};
    walk.pad.dy = 150;
    queries = 0;
    for (int i = 0; i < 2 * hz; ++i) {
        p.update(walk, dt);
        assert(p.z() > 5.4f);
        if (p.onPlatform() && std::abs(p.x() - start[0]) < 0.5f) break;
    }
    assert(p.onPlatform() && queries > hz);
    const int ashore = queries;
    float x, y, z, h;
    p.netPose(&x, &y, &z, &h);
    assert(std::abs(z - 3.93f) < 0.01f && std::abs(x) < 0.5f);

    // Sweep every exported pose. A stationary rider keeps the same local
    // broadcast while the world-space feet turn and translate with the boat.
    const auto* path = east ? kBoatEW : kBoatWE;
    const int count = east ? kBoatEWCount : kBoatWECount;
    const float duration = east ? kBoatEWDuration : kBoatWEDuration;
    float s[4];
    sampleBoatPath(path, count, duration, -1.0f, s);
    for (int k = 0; k < 4; ++k) assert(s[k] == path[0][k]);
    const float midpoint = ((count - 2) * kBoatPathStep + duration) * 0.5f;
    sampleBoatPath(path, count, duration, midpoint, s);
    for (int k = 0; k < 4; ++k)
        assert(std::abs(s[k] - (path[count - 2][k] + path[count - 1][k]) * 0.5f) < 0.0001f);
    for (int i = 0; i < count; ++i) {
        const float t = i == count - 1 ? duration : i * kBoatPathStep;
        sampleBoatPath(path, count, duration, t, s);
        for (int k = 0; k < 4; ++k) assert(std::abs(s[k] - path[i][k]) < 0.0001f);
        p.setPlatform(&deck, s[0], s[1], s[2], s[3]);
        p.update(Input{}, dt);
        assert(p.onPlatform() && queries == ashore);
        const float a = s[3] * (3.14159265f / 180.0f);
        assert(std::abs(p.x() - (s[0] + x * std::cos(a) - y * std::sin(a))) < 0.001f);
        assert(std::abs(p.y() - (s[1] + x * std::sin(a) + y * std::cos(a))) < 0.001f);
        assert(std::abs(p.z() - (s[2] + z)) < 0.001f);
        float nx, ny, nz, nh;
        p.netPose(&nx, &ny, &nz, &nh);
        assert(nx == x && ny == y && nz == z && nh == h);
    }

    sampleBoatPath(path, count, duration, duration + 0.01f, s);
    for (int k = 0; k < 4; ++k) assert(s[k] == path[count - 1][k]);

    // Back out onto the other pier. Pose broadcasts return to world space.
    walk.pad.dy = -150;
    for (int i = 0; i < 4 * hz; ++i) {
        p.update(walk, dt);
        assert(p.z() > 5.0f);
        if (east ? p.x() >= 57.0f : p.x() <= -107.0f) break;
    }
    assert(!p.onPlatform() && queries > ashore + hz);
    assert(east ? p.x() >= 57.0f : p.x() <= -107.0f);
    p.netPose(&x, &y, &z, &h);
    assert(x == p.x() && y == p.y() && z == p.z() && h == p.headingDeg());
    std::printf("%d Hz from %s: boarded, rode %d poses and returned to shore\n", hz, east ? "east" : "west", count);
}
} // namespace

int main(int argc, char** argv) {
    assert(argc == 4);
    CollisionWorld deck, dock, piers;
    assert(deck.load(argv[1]));
    assert(dock.load(argv[2]));
    assert(piers.load(argv[3]));
    for (int hz : {30, 60})
        for (bool east : {true, false}) ride(deck, dock, piers, hz, east);
}
