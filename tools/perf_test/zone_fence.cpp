// Exercise the device-only update and draw paths without a GPU, SD files or threads.
#include "world/collision.h"
#define private public
#include "world/zone.h"
#undef private
#include "render/renderer.h"

static unsigned syncs;
static bool highRate;
constexpr unsigned SYSCLOCK_ARM11 = 268000000;
static uint64_t ticks;
static uint64_t svcGetSystemTick() { return ticks; }
static void svcSleepThread(long long) { assert(false); }
namespace tt::render {
ModelStaging::Result ModelStaging::pump(Model& model, unsigned budget) {
    assert(bytes && budget);
    if (!model.loaded()) model.allocate(bytes);
    ++calls;
    lastBudget = budget;
    ticks += uint64_t{costUs} * (SYSCLOCK_ARM11 / 1000000);
    return result;
}
}
namespace tt::gpu { void frameSync() { ++render::epoch; ++syncs; } }
namespace tt::gpu { bool highFrameRate() { return highRate; } }
namespace tt::mem { unsigned linearFreeBytes() { return (24u << 20) - render::allocated; } }
#include "world/zone.cpp"
void tt::crash::installForThisThread() {}
namespace tt::log { void write(const char*, ...) {} }

using namespace tt::world;
using Impl = Zone::Impl;

static Impl& plan(Zone& zone, unsigned count, bool fenced = true) {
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
    if (fenced) zone.frameFence();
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

using Stage = tt::render::ModelStaging;
static Stage& upload(Impl& z, unsigned i, bool far, unsigned us) {
    auto& c = z.chunks[i];
    c.size = c.lowSize = c.draws = c.lowDraws = 1;
    c.geom = 64;
    c.lowGeom = 11;
    c.lowTex = 17;
    z.desired[i] = z.card[i] = z.inCone[i] = true;
    z.choice[i] = far;
    z.order[z.numOrder++] = i;
    auto& job = z.jobs[i];
    job.chunk = i;
    job.lod = far;
    job.staging.bytes = far ? 28 : 64;
    job.staging.costUs = us;
    job.state = Impl::Uploading;
    return job.staging;
}

static void profile(bool newer, bool rate60, bool constrained = false) {
    highRate = rate60;
    tt::render::setActiveQuality(newer, rate60, constrained);
}

static void viewBudgets() {
    constexpr uint32_t mib = 1u << 20;
    static_assert(tt::mem::kHeapBudget == 24 * mib && tt::mem::kLinearBudget == 24 * mib);
    static_assert(Zone::kGeometryBudget == 6 * mib && Zone::kTextureBudget == 8 * mib);
    static_assert(Zone::kDrawBudget == 130 && kSubmitDrawCap == 150 && Zone::kTriangleBudget == 15000);

    // A failed submission must leave room for a smaller mesh in the same view.
    uint32_t draws = 130, tris = 14900;
    assert(!admitFrame(draws, tris, 21, 100));
    assert(!admitFrame(draws, tris, 20, 101));
    assert(draws == 130 && tris == 14900);
    assert(admitFrame(draws, tris, 20, 100));
    assert(draws == 150 && tris == 15000);

    // Offscreen cover must fit both its own allowance and the remaining zone space.
    Zone zone;
    auto& z = plan(zone, 1);
    zone.setRetainBudget(2 * mib, 6 * mib);
    z.coverGeom = mib - 64;
    z.coverTex = 2 * mib - 128;
    Chunk mesh{};
    mesh.geom = 64;
    mesh.tex = 128;
    assert(coverFits(z, mesh));
    ++mesh.geom;
    assert(!coverFits(z, mesh));
    --mesh.geom;
    ++mesh.tex;
    assert(!coverFits(z, mesh));
    --mesh.tex;
    zone.setRetainBudget(5 * mib + 1, 6 * mib);
    assert(!coverFits(z, mesh));
    zone.setRetainBudget(5 * mib, 6 * mib + 1);
    assert(!coverFits(z, mesh));
    zone.setRetainBudget(5 * mib, 6 * mib);
    assert(coverFits(z, mesh));
}

static void uploadBudget(bool newer, bool rate60, bool fenced, bool constrained = false) {
    profile(newer, rate60, constrained);
    Zone zone;
    auto& z = plan(zone, 1, fenced);
    auto& mesh = upload(z, 0, false, 1250);
    mesh.result = Stage::Result::Pending;
    const bool shared = rate60 && fenced;
    const unsigned allowance = shared || (!newer && rate60) ? 3000 : 8000;
    assert(zone.update({}) && mesh.calls == 1 && mesh.lastBudget == allowance);
    assert(zone.cardPending() && z.inflightGeom == 64 && tt::render::allocated == 64);
    // Simulate an upload that overshoots its last slice. Another update
    // before FrameBegin must not grant a fresh 3 ms at 60 Hz.
    mesh.costUs = 1800;
    assert(zone.update({}) && mesh.calls == 2);
    assert(mesh.lastBudget == (shared ? 1750 : allowance));
    mesh.result = Stage::Result::Complete;
    assert(zone.update({}) && mesh.calls == (shared ? 2u : 3u));
    assert(zone.cardPending() == shared);
    if (shared) {
        fence(zone);
        assert(zone.update({}) && mesh.calls == 3 && mesh.lastBudget == allowance);
    }
    assert(!zone.loading() && !z.inflightGeom && !syncs);
}

static void stoppedClock(bool blocking) {
    profile(false, true);
    Zone zone;
    auto& z = plan(zone, 1);
    auto& mesh = upload(z, 0, false, 0);
    mesh.result = Stage::Result::Pending;
    assert(zone.update({}) && zone.update({}) && mesh.calls == 1 && zone.cardPending());
    mesh.result = Stage::Result::Complete;
    if (blocking) {
        // A blocking caller has no FrameBegin to renew an exhausted budget.
        zone.finishLoading({}, nullptr, nullptr);
    } else {
        fence(zone);
        assert(zone.update({}));
    }
    assert(!zone.cardPending() && mesh.calls == 2 && mesh.lastBudget == 3000);
}

static void interruptedUpload(bool newer) {
    profile(newer, true);
    Zone zone;
    auto& z = plan(zone, 1);
    auto& mesh = upload(z, 0, false, 3000);
    mesh.result = Stage::Result::Pending;
    assert(zone.update({}) && zone.update({}) && mesh.calls == 1 && mesh.lastBudget == 3000);
    fence(zone);
    profile(newer, false);
    assert(zone.update({}) && mesh.calls == 2 && mesh.lastBudget == 8000);
    assert(zone.cardPending() && tt::render::allocated == 64);
    fence(zone);
    profile(newer, true);
    mesh.result = Stage::Result::Error;
    assert(zone.update({}) && mesh.calls == 3 && mesh.lastBudget == 3000);
    assert(z.failed[0] && z.jobs[0].state == Impl::Free && !z.resident[0]);
    assert(!zone.cardPending() && !z.inflightGeom && !tt::render::allocated);
}

static void uploadPriority() {
    profile(false, true);
    Zone zone;
    auto& z = plan(zone, 3);
    resident(z, 0, true);
    auto& upgrade = upload(z, 0, false, 900);
    auto& missing = upload(z, 1, false, 700);
    auto& far = upload(z, 2, true, 500);
    z.jobs[2].state = Impl::Reading;
    assert(zone.update({}) && !upgrade.calls && missing.calls == 1 && zone.cardPending());
    // The worker completes a far mesh between the two updates. It can
    // still spend the remainder even after a near mesh finished.
    z.jobs[2].state = Impl::Uploading;
    assert(zone.update({}) && !upgrade.calls && far.calls == 1 && far.lastBudget == 2300);
    assert(!zone.cardPending() && zone.loading() && zone.chunkLod(0) == 1);
    fence(zone);
    assert(zone.update({}) && upgrade.calls == 1 && !zone.loading());
}

static void deferredNear() {
    profile(false, true);
    Zone zone;
    auto& z = plan(zone, 2);
    for (int i = 0; i < 2; ++i) {
        upload(z, i, false, 0);
        z.jobs[i].model.allocate(64);
        z.jobs[i].state = Impl::Done;
    }
    assert(zone.update({}) && zone.update({}) && z.resident[0] && !z.resident[1]);
    assert(z.inflightGeom == 64 && z.jobs[1].state == Impl::Done && !zone.loadsQueued());
    fence(zone);
    assert(zone.update({}) && !zone.loading() && !z.inflightGeom);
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

// Loopy Lane can have room for just one of two far meshes during a turn.
// The smaller segment inside the foreground must survive the larger facade.
static void foregroundCover(bool rate60) {
    profile(true, rate60);
    Zone zone;
    auto& z = plan(zone, 3);
    z.cell = 0;
    resident(z, 0, false);
    z.chunks[0].tris = 14000;
    for (int i = 1; i <= 2; ++i) {
        resident(z, i, true);
        z.choice[i] = 1;
        auto& c = z.chunks[i];
        c.min[0] = i == 1 ? 56 : 44;
        c.max[0] = c.min[0] + (i == 1 ? 40 : 4);
        c.lowTris = i == 1 ? 787 : 341;
    }
    zone.setCamera({}, {1, 0, 0});
    tt::render::Renderer renderer;
    zone.draw(renderer, {});
    assert(z.drawnLast[0] && !z.drawnLast[1] && z.drawnLast[2]);
    assert(zone.triangles() == 14341 && zone.drawCalls() == 2);
    fence(zone);
}

static void pinnedUpgrade(bool texture) {
    profile(true, true);
    Zone zone;
    auto& z = plan(zone, 2);
    zone.setCamera({}, {1, 0, 0});
    resident(z, 0, true);
    resident(z, 1, false);
    z.inCone[0] = true;
    z.order[1] = 1;
    z.numOrder = 2;
    z.chunks[1].min[0] = z.chunks[1].max[0] = -100;
    // One byte too large even after replacing chunk 0's far mesh.
    if (texture) {
        z.chunks[1].tex = Zone::kTextureBudget - 1024;
        z.chunks[0].tex = 1025;
    } else {
        z.chunks[1].geom = Zone::kGeometryBudget - 63;
    }
    assert(zone.update({}) && !zone.loadsQueued());
    assert(zone.chunkLod(0) == 1 && zone.chunkLod(1) == 0 && !z.keepHigh[0]);
    z.tick = 120;
    assert(zone.update({}) && zone.loadsQueued() == 1);
    assert(zone.chunkLod(0) == 1 && zone.chunkLod(1) == -1);
    assert(z.jobs[0].chunk == 0 && z.jobs[0].lod == 0);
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

static void coveredDeparture() {
    Zone zone;
    assert(zone.pauseReads());
    zone.resumeReads();
    auto& z = plan(zone, 3);
    z.thread = loaderMain;
    auto& a = z.jobs[0];
    auto& b = z.jobs[1];
    a.seq = 1;
    b.seq = 0xffffffffu;
    a.state = b.state = Impl::Queued;
    assert(claimRead(z) == &b);
    assert(!zone.pauseReads() && !claimRead(z));
    assert(b.state == Impl::Reading && a.state == Impl::Queued && !z.lock.held);
    b.state = Impl::Uploading;
    assert(zone.pauseReads() && !claimRead(z));
    zone.resumeReads();
    assert(claimRead(z) == &a && b.state == Impl::Uploading);
    assert(!zone.pauseReads());
    a.state = Impl::Failed;
    assert(zone.pauseReads());
    b.state = Impl::Queued;
    assert(!claimRead(z));
    zone.resumeReads();
    z.quit = true;
    assert(!claimRead(z) && !z.lock.held);
    std::puts("Covered departure: drain, ordering, resume and shutdown PASS");
}

int main() {
    viewBudgets();
    foregroundCover(false);
    foregroundCover(true);
    pinnedUpgrade(false);
    pinnedUpgrade(true);
    coveredDeparture();
    uploadBudget(false, true, true);
    uploadBudget(false, true, true, true);
    uploadBudget(false, true, false); // startup and facility rooms
    uploadBudget(false, false, true);
    uploadBudget(true, false, true);
    uploadBudget(true, true, false);
    uploadBudget(true, true, true);
    stoppedClock(false);
    stoppedClock(true);
    interruptedUpload(false);
    interruptedUpload(true);
    uploadPriority();
    deferredNear();
    profile(false, false);
    std::puts("Zone uploads: repeated updates, stopped clock, blocking load and coverage priority PASS");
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
