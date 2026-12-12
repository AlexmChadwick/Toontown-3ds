// Host plan check on a current Toontown Central bake. No GPU or SD timing.
#include "world/zone.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace tt::log { void write(const char*, ...) {} }

static int orbit(const char* path, bool newer, bool nextFrame) {
    using namespace tt::world;
    tt::render::setActiveQuality(newer);
    Zone zone;
    if (!zone.load(path) || zone.branchZone() != 2000) {
        std::fprintf(stderr, "Need Toontown Central at %s (%s)\n", path, zone.error());
        return 1;
    }
    zone.setRetainBudget((newer ? 3u : 2u) << 20, (newer ? 7u : 6u) << 20);
    // The four TTC autotest positions plus the centre. Keep the same cache
    // through the walk. Each turn starts after a stationary loading interval.
    const Vec3 positions[] = {{75.7f, 1, 5}, {-81.5f, -86.8f, 1}, {101, -117, 5},
                              {-38, 31.6f, 1}, {0, 0, 1}};
    unsigned peakGeom = 0, peakTex = 0, peakDraw = 0, peakTris = 0;
    unsigned samples = 0, missing = 0;
    for (const auto& feet : positions) {
        for (int step = -120; step < 180; ++step) {
            const float angle = std::max(step, 0) * 3.14159265f / 90;
            const Vec3 eye{feet.x - 10*cosf(angle), feet.y - 10*sinf(angle), feet.z + 5};
            zone.setCamera(eye, {feet.x, feet.y, feet.z + 3});
            // Publish earlier requests before this plan. A same-step completion
            // can otherwise hide a missing far mesh for exactly one frame.
            if (nextFrame) zone.completeLoads();
            if (!zone.update(feet)) return 1;
            // Simulate pending reads during the turn on alternate steps.
            if (!nextFrame && (step < 0 || step % 2 == 0)) zone.completeLoads();
            peakGeom = std::max(peakGeom, zone.geometryBytes());
            peakTex = std::max(peakTex, zone.textureBytes());
            peakDraw = std::max(peakDraw, zone.drawCalls());
            peakTris = std::max(peakTris, zone.triangles());
            if (step < 0) continue;
            char plan[4096];
            zone.describePlan(plan, sizeof(plan));
            ++samples;
            if (std::strstr(plan, ":x")) {
                if (!missing) std::fprintf(stderr, "First missing chunk at sample %u: %s\n", samples, plan);
                ++missing;
            }
        }
    }
    std::printf("%s %s: %u/%u samples missing a resident chunk, peaks %u geometry %u textures %u draws %u tris\n",
                newer ? "New" : "Old", nextFrame ? "next frame" : "alternating",
                missing, samples, peakGeom, peakTex, peakDraw, peakTris);
    return missing || !peakDraw || peakDraw > 150 || peakTris > Zone::kTriangleBudget ||
           peakGeom > Zone::kGeometryBudget || peakTex > Zone::kTextureBudget;
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    int failed = 0;
    for (bool nextFrame : {false, true}) {
        failed |= orbit(argv[1], false, nextFrame);
        failed |= orbit(argv[1], true, nextFrame);
    }
    return failed;
}
