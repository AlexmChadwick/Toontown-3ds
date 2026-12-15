// Exercise the device-only update and draw paths without a GPU, SD files or threads.
#include "world/collision.h"
#define private public
#include "world/zone.h"
#undef private
#include "render/renderer.h"

static unsigned syncs;
constexpr unsigned SYSCLOCK_ARM11 = 268000000;
static uint64_t svcGetSystemTick() { return 0; }
static void svcSleepThread(long long) { assert(false); }
namespace tt::gpu { void frameSync() { ++render::epoch; ++syncs; } }
namespace tt::gpu { bool highFrameRate() { return false; } }
namespace tt::mem { unsigned linearFreeBytes() { return (24u << 20) - render::allocated; } }
#include "world/zone.cpp"
void tt::crash::installForThisThread() {}
namespace tt::log { void write(const char*, ...) {} }

using namespace tt::world;
using Impl = Zone::Impl;

static Impl& plan(Zone& zone, unsigned count) {
    assert(tt::render::allocated == 0);
    syncs = 0;
    zone.impl_ = new Impl;
    auto& z = *zone.impl_;
    z.h.version = 2;
    z.h.chunks = count;
    z.chunks = static_cast<Chunk*>(calloc(count, sizeof(Chunk)));
    z.models = new tt::render::Model[count];
    z.parkedModels = new tt::render::Model[count];
    z.planned = true;
    zone.frameFence();
    return z;
}

static void resident(Impl& z, unsigned i, bool far) {
    auto& c = z.chunks[i];
    c.size = c.lowSize = c.draws = c.lowDraws = 1;
    c.geom = 64;
    c.lowGeom = 11;
    c.lowTex = 17;
    z.resident[i] = z.desired[i] = true;
    z.lod[i] = far;
    z.models[i].allocate(far ? 28 : 64);
}

static void draw(Zone& zone) {
    tt::render::Renderer renderer;
    zone.draw(renderer, {});
    // The second eye misses these meshes. The first eye still owns them.
    zone.draw(renderer, {500, 0, 0});
    assert(zone.impl_->submitted[0] && !zone.impl_->drawnLast[0]);
}

static void fence(Zone& zone) {
    auto& z = *zone.impl_;
    const auto expected = tt::render::allocated - z.retiredBytes;
    ++tt::render::epoch;
    zone.frameFence();
    assert(tt::render::allocated == expected && !z.retiredBytes && !z.retiredCount);
    assert(!z.replacedGeom && !z.replacedTex && !z.submitted[0]);
}

static void replacement(bool submitted) {
    Zone zone;
    auto& z = plan(zone, 1);
    resident(z, 0, true);
    z.inCone[0] = true;
    z.numOrder = 1;
    if (submitted) draw(zone);
    auto& job = z.jobs[0];
    job.model.allocate(64);
    job.state = Impl::Done;
    for (int i = 0; i < 2; ++i) {
        assert(zone.update({}) && zone.chunkLod(0) == 0 && !syncs);
        assert(z.retiredCount == int(submitted) && z.retiredBytes == (submitted ? 28u : 0u));
        assert(z.inflightGeom == (submitted ? 11u : 0u) && z.inflightTex == (submitted ? 17u : 0u));
        assert(tt::render::allocated == 64 + z.retiredBytes);
    }
    fence(zone);
    assert(zone.update({}) && !z.inflightGeom && !z.inflightTex && !syncs);
}

static void saturation(bool covered) {
    Zone zone;
    constexpr int count = 9;
    auto& z = plan(zone, count + 1);
    for (int i = 0; i < count; ++i) resident(z, i, false);
    if (covered) resident(z, count, true);
    draw(zone);
    // Cut to one near mesh that needs all nine old allocations evicted.
    for (int i = 0; i < count; ++i) z.desired[i] = false;
    z.desired[count] = z.inCone[count] = true;
    z.order[0] = count;
    z.numOrder = 1;
    z.chunks[count].geom = count * 64;
    z.chunks[count].size = 1;
    zone.setRetainBudget(count * 64 + (covered ? 11 : 0), 1024);
    assert(zone.update({}));
    assert(z.retiredCount == 8 && z.retiredBytes == 8 * 64 && !z.replacedGeom && !z.replacedTex);
    if (covered) {
        // Detail may wait. Do not sync or evict the last submitted victim.
        assert(!syncs && !zone.loadsQueued() && z.resident[8] && zone.chunkLod(count) == 1);
        // A tighter cache can also request an optional trim before FrameBegin.
        z.numOrder = 0;
        zone.setRetainBudget(11, 1024);
        assert(zone.update({}) && !syncs && z.resident[8] && z.retiredCount == 8);
        z.numOrder = 1;
        zone.setRetainBudget(count * 64 + 11, 1024);
        fence(zone);
        assert(zone.update({}) && !syncs);
    } else {
        // A hole must not wait. One sync protects the ninth allocation.
        assert(syncs == 1);
        fence(zone);
    }
    assert(zone.loadsQueued() == 1 && !z.resident[8] && tt::render::allocated == (covered ? 28u : 0u));
}

// A large tile to the side and a slightly smaller one just outside the
// forward view both need far cover. Check the order sent to the SD worker.
static void coverOrder(bool newer, bool turning) {
    tt::render::setActiveQuality(newer);
    Zone zone;
    auto& z = plan(zone, 3);
    zone.setRetainBudget((newer ? 3u : 2u) << 20, (newer ? 7u : 6u) << 20);
    resident(z, 0, false);
    z.vis = static_cast<uint16_t*>(calloc(3, sizeof(uint16_t)));
    z.chunks[0].numVis = 3;
    auto tile = [&](int i, float x, float y, float radius) {
        z.vis[i] = i;
        auto& c = z.chunks[i];
        c.lowSize = c.lowDraws = c.lowGeom = 1;
        c.min[0] = x - radius; c.max[0] = x + radius;
        c.min[1] = y - radius; c.max[1] = y + radius;
        c.min[2] = -radius; c.max[2] = radius;
    };
    tile(1, 200, 0, 10);
    tile(2, 180, 80, 9);
    z.plannedCam = turning;
    z.planFwd = {1, 0, 0};
    zone.setCamera({}, {0, 1, 0});
    assert(zone.update({}) && zone.loadsQueued() == 2);
    assert(!z.inCone[1] && !z.inCone[2] && z.jobs[0].lod == 1 && z.jobs[1].lod == 1);
    assert(z.jobs[0].chunk == (turning && !newer ? 2 : 1));
}

static void prepareMasks() {
    Zone zone;
    zone.prepareStreetMask(1);
    auto& z = plan(zone, 5);
    for (int i = 0; i < 4; ++i) resident(z, i, i == 1);
    struct Probe { unsigned revision, visits; } probe{17, 0};
    zone.setDrawHook([](void* data, tt::render::Model& m, bool far) {
        auto& p = *static_cast<Probe*>(data);
        assert(m.submitted < tt::render::epoch && far == (m.bytes == 28));
        ++p.visits;
        m.revision = p.revision;
    }, &probe);
    z.parked[2] = true;
    z.desired[3] = false;
    zone.prepareStreetMask(0);
    assert(!probe.visits);
    // Publish the owners under the card, then begin the first reveal
    // behind a new fence. Keep its first mask and stage the next mesh.
    zone.prepareStreetMask(probe.revision);
    assert(probe.visits == 1 && z.models[0].revision == 17 && !z.models[1].revision);
    ++tt::render::epoch;
    zone.frameFence();
    zone.prepareStreetMask(probe.revision);
    assert(probe.visits == 2 && z.models[0].revision == 17 && z.models[1].revision == 17);
    zone.prepareStreetMask(probe.revision);
    assert(probe.visits == 2 && z.models[1].revision == 17);
    z.models[1].unload();
    resident(z, 1, false);
    zone.prepareStreetMask(probe.revision);
    assert(probe.visits == 3 && z.models[1].revision == 17);
    z.submitted[0] = true;
    z.models[0].submitted = tt::render::epoch;
    ++probe.revision;
    zone.prepareStreetMask(probe.revision);
    assert(probe.visits == 4 && z.models[0].revision == 17 && z.models[1].revision == 18);
    ++tt::render::epoch;
    zone.frameFence();
    zone.prepareStreetMask(probe.revision);
    assert(probe.visits == 5 && z.models[0].revision == 18);
    assert(!z.models[2].revision && !z.models[3].revision);
    z.parked[2] = false;
    std::puts("Arrival masks: one eligible mesh per frame, GPU fence, parking, replacement and owner change PASS");
}

int main() {
    prepareMasks();
    replacement(false);
    replacement(true);
    saturation(true);
    saturation(false);
    coverOrder(false, false);
    coverOrder(false, true);
    coverOrder(true, true);
    assert(!tt::render::allocated);
    std::puts("Zone GPU lifetime: two eyes, replacement charges, eight retirements and ninth eviction PASS");
}
