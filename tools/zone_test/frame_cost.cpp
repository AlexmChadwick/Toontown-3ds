// Compare stdout between revisions for identical plans, budgets and streaming.
// Timings go to stderr. Compile as for view_plan.cpp with -O2 and pass a zones directory.
#include "world/zone.h"
#include <cstdlib>
#include <chrono>
#include <cmath>
#include <cstdio>
namespace tt::log { void write(const char*, ...) {} }
namespace tt::render { class Renderer {}; }

namespace {
using namespace tt::world;
using Clock = std::chrono::steady_clock;
struct Scene { int id; Vec3 feet; };
constexpr Scene scenes[] = {
    {2000, {-81.5f, -86.8f, 1}}, {2000, {75.7f, 1, 5}},
    {2100, {-130, -115, 0.5f}}, {1000, {-115, -28, 6}}
};

void run(const char* dir, Scene scene, bool newer, int cycles) {
    tt::render::setActiveQuality(newer);
    char path[2048];
    snprintf(path, sizeof(path), "%s/%d.tz", dir, scene.id);
    Zone zone;
    if (!zone.load(path)) {
        std::fprintf(stderr, "%s: %s\n", path, zone.error());
        std::exit(1);
    }
    zone.setRetainBudget((newer ? 3u : 2u) << 20, (newer ? 7u : 6u) << 20);
    const Vec3 p = scene.feet;
    tt::render::Renderer renderer;
    auto step = [&](int frame, bool trace) {
        const float a = frame < 60 ? 0.0f : (frame - 60) * 0.02618f;
        const Vec3 eye{p.x + 14.0f * std::cos(a), p.y + 14.0f * std::sin(a), p.z + 7};
        zone.setCamera(eye, p, frame < 180 ? 55.0f : tt::render::kTopFovYDeg);
        if (!zone.update(p)) std::abort();
        if (!frame) zone.warmAround(p, tt::render::baseQuality().drawDistance * 1.35f);
        zone.draw(renderer, eye, tt::render::activeQuality().drawDistance);
        if (trace) {
            char plan[4096];
            zone.describePlan(plan, sizeof(plan));
            std::printf("%d %d %d %u %u %u %u %u %u %d %d %s\n", scene.id, newer, frame,
                        zone.drawCalls(), zone.triangles(), zone.geometryBytes(), zone.textureBytes(),
                        zone.loadsQueued(), zone.detailReloads(), zone.cardPending(), zone.loading(), plan);
        }
        zone.completeLoads();
    };
    for (int f=0; f<300; ++f) step(f,true);
    if (!cycles) return;
    for (int orbit=0; orbit<=1; ++orbit) {
        const auto start = Clock::now();
        for (int i=0; i<cycles; ++i)
            for (int f=0; f<300; ++f) step(orbit ? f : 1, false);
        const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-start).count();
        std::fprintf(stderr, "%s %d x%.0f %s %.1f ns/frame\n", newer ? "new" : "old", scene.id,
                     p.x, orbit ? "orbit" : "still", double(ns)/(cycles * 300));
    }
}
}

int main(int argc, char** argv) {
    if (argc<2) return 2;
    for (int profile=0; profile<2; ++profile)
        for (const Scene& scene : scenes) run(argv[1], scene, profile != 0, argc>2 ? std::atoi(argv[2]) : 0);
}
