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
static unsigned expectedSleeps;
static void svcSleepThread(long long ns) {
    assert(ns == 2000000 && expectedSleeps);
    --expectedSleeps;
}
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
static unsigned linearCapacity = 24u << 20;
namespace tt::mem { unsigned linearFreeBytes() { return linearCapacity - render::allocated; } }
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
    if (fenced) { zone.paceUploads(); zone.frameFence(); }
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

// Compare the cached cone with the original angle calculation, including
// tangent spheres, the forward clamp, zero extent and very wide lenses.
static void coneEdges() {
    unsigned cases = 0;
    auto check = [&](const ConeAxis& axis, float side, float ahead, float ratio) {
        const bool expected = atan2f(side, ahead) <= axis.half + asinf(ratio) + kConeMargin;
        assert(axis.contains(side, ahead, ratio) == expected);
        ++cases;
    };
    Zone zone;
    auto& z = plan(zone, 0);
    for (float lens : {1.1f, 40.2f, 55.f, 90.f, 169.f, 0.f}) {
        zone.setCamera({}, {0, 1, 0}, lens);
        const float half = lens ? lens * .5f * 3.14159265f / 180.f : kHalfFovV;
        assert(z.vertical.half == half && z.horizontal.half == atanf(tanf(half) * (400.f / 240.f)));
        for (const auto& axis : {z.horizontal, z.vertical}) {
            for (int i = 0; i <= 256; ++i) {
                const float ratio = i / 256.f;
                for (float ahead : {.001f, 1.f, 30.f, 8000.f}) {
                    for (int k = 0; k < 32; ++k) check(axis, k * 0.125f * ahead, ahead, ratio);
                    const float edge = axis.half + asinf(ratio) + kConeMargin;
                    if (edge >= 1.5707963f) continue;
                    const float side = tanf(edge) * ahead;
                    check(axis, side, ahead, ratio);
                    check(axis, nextafterf(side, 0), ahead, ratio);
                    check(axis, nextafterf(side, INFINITY), ahead, ratio);
                }
            }
        }
    }
    std::printf("Zone visibility: %u angle comparisons passed\n", cases);
}

static void batchCulling() {
    Zone zone;
    auto& z = plan(zone, 2);
    resident(z, 0, false);
    resident(z, 1, true);
    const float placement[] = {1,0,0, 0,1,0, 0,0,1, 0,4,0};
    for (bool newer : {false, true}) for (bool fast : {false, true}) {
        profile(newer, fast);
        for (bool placed : {false, true}) {
            tt::render::Renderer r;
            for (int eye : {-1, 1})
                zone.draw(r, {float(eye), 0, 0}, 120, placed ? placement : nullptr);
            assert(r.passes == 8); // near and far, two passes per eye
            assert(r.bounded == (!newer && !placed ? r.passes : 0));
            fence(zone);
        }
    }
}

static void uploadBudget(bool newer, bool rate60, bool fenced, bool constrained = false) {
    profile(newer, rate60, constrained);
    Zone zone;
    auto& z = plan(zone, 1, fenced);
    auto& mesh = upload(z, 0, false, 1250);
    mesh.result = Stage::Result::Pending;
    const bool shared = fenced && (rate60 || !newer);
    const unsigned allowance = rate60 && (fenced || !newer) ? 3000 : 8000;
    assert(zone.update({}) && mesh.calls == 1 && mesh.lastBudget == allowance);
    assert(zone.cardPending() && z.inflightGeom == 64 && tt::render::allocated == 64);
    // Simulate an upload that overshoots its last slice. Another update
    // before FrameBegin must not grant a second full allowance.
    mesh.costUs = allowance - 1250 + 50;
    assert(zone.update({}) && mesh.calls == 2);
    assert(mesh.lastBudget == (shared ? allowance - 1250 : allowance));
    mesh.result = Stage::Result::Complete;
    assert(zone.update({}) && mesh.calls == (shared ? 2u : 3u));
    assert(zone.cardPending() == shared);
    if (shared) {
        fence(zone);
        assert(zone.update({}) && mesh.calls == 3 && mesh.lastBudget == allowance);
    }
    assert(!zone.loading() && !z.inflightGeom && !syncs);
}

// Reload the main place mid frame. Neither the new zone nor a failed frame
// begin (no frameFence) may grant another allowance.
static void reloadedZone(bool newer, bool rate60) {
    profile(newer, rate60);
    const bool shared = rate60 || !newer;
    const unsigned allowance = rate60 ? 3000 : 8000;
    Zone zone;
    auto& before = plan(zone, 1);
    upload(before, 0, false, 1250).result = Stage::Result::Pending;
    assert(zone.update({}));
    zone.unload();
    auto& z = plan(zone, 1, false);
    auto& mesh = upload(z, 0, false, allowance - 1250);
    mesh.result = Stage::Result::Pending;
    for (unsigned i = 1; i <= 4; ++i) {
        assert(zone.update({}) && mesh.calls == (shared ? 1 : i));
        assert(mesh.lastBudget == (shared ? allowance - 1250 : allowance));
    }
    // Retirement still waits for the replacement's own first fence.
    assert(!z.deferRetirement && zone.cardPending());
    mesh.result = Stage::Result::Complete;
    const unsigned calls = mesh.calls;
    fence(zone);
    assert(zone.update({}) && mesh.calls == calls + 1 && mesh.lastBudget == allowance);
    assert(!zone.loading() && z.deferRetirement && !syncs);
    // A begin with no zone loaded also starts a new frame.
    zone.unload();
    zone.frameFence();
    auto& next = plan(zone, rate60 ? 3 : 1, false);
    auto& first = upload(next, 0, false, 1000);
    assert(zone.update({}) && first.lastBudget == allowance && next.resident[0]);
    if (rate60) {
        // Both limits apply before this zone's first fence. Leave time for
        // another upload and supply an already uploaded mesh independently.
        auto& second = upload(next, 1, false, 500);
        upload(next, 2, false, 0);
        next.jobs[2].model.allocate(64);
        next.jobs[2].state = Impl::Done;
        assert(zone.update({}) && zone.update({}));
        assert(!second.calls && !next.resident[1]);
        assert(next.jobs[2].state == Impl::Done && !next.resident[2]);
        fence(zone);
        assert(zone.update({}) && second.calls == 1 && next.resident[1]);
        assert(!next.resident[2]);
        fence(zone);
        assert(zone.update({}) && next.resident[2]);
    }
    assert(!zone.loading());
}

static void stoppedClock(bool blocking, bool rate60) {
    profile(false, rate60);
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
    assert(!zone.cardPending() && mesh.calls == 2);
    assert(mesh.lastBudget == (rate60 && !blocking ? 3000u : 8000u));
}

static void blockingAllowance(bool newer, bool rate60) {
    profile(newer, rate60);
    Zone zone;
    auto& z = plan(zone, 4);
    upload(z, 0, false, 1250);
    assert(zone.update({}) && z.resident[0]);
    auto& a = upload(z, 1, false, 4000);
    auto& b = upload(z, 2, false, 500);
    expectedSleeps = 1; // one near publication per blocking pass
    zone.finishLoading({});
    assert(!expectedSleeps && !zone.loading() && !syncs);
    assert(a.calls == 1 && a.lastBudget == 8000 && b.calls == 1 && b.lastBudget == 8000);
    assert(zone.uploads_.nearUploaded == rate60 && zone.uploads_.nearPublished == rate60);
    // No intervening fence. The far upload gets exactly the time left
    // by the first near upload, or a full per-update slice on New at 30.
    auto& far = upload(z, 3, true, 500);
    assert(zone.update({}) && far.lastBudget == (rate60 ? 1750u : newer ? 8000u : 6750u));
}

static void cardReveal() {
    profile(false, false);
    Zone zone;
    auto& z = plan(zone, 3);
    auto& first = upload(z, 0, false, 5000);
    auto& second = upload(z, 1, false, 3000);
    // A second update can still publish the last near mesh under the
    // card. The following reveal loop has no intervening GPU fence.
    assert(zone.update({}) && first.calls == 1 && !second.calls);
    assert(zone.update({}) && second.calls == 1 && second.lastBudget == 3000);
    assert(!zone.cardPending());
    auto& reveal = upload(z, 2, false, 1000);
    z.card[2] = false;
    assert(zone.update({}) && !reveal.calls);
    fence(zone);
    assert(zone.update({}) && reveal.calls == 1 && reveal.lastBudget == 8000);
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

// Keep both sides of a swap charged until publication. A warm mesh
// outside the visible set can still face the camera on a street corner.
static void swapBudget(bool warm, bool textures) {
    profile(true, false);
    Zone zone;
    auto& z = plan(zone, 2);
    zone.setCamera({}, {0, 1, 0});
    resident(z, 0, true);
    resident(z, 1, false);
    z.order[0] = 0;
    z.numOrder = 1;
    z.inCone[0] = true;
    z.desired[1] = z.inCone[1] = !warm;
    if (warm) {
        z.preload = z.warm[1] = true;
        z.warmOrder[z.numWarm++] = 1;
    }
    // The new detail would fit only after dropping the old far model.
    if (textures) {
        z.chunks[0].tex = 32;
        z.chunks[1].tex = Zone::kTextureBudget - 32;
    } else {
        z.chunks[1].geom = Zone::kGeometryBudget - 64;
    }
    assert(zone.update({}));
    assert(z.geom + z.inflightGeom <= Zone::kGeometryBudget);
    assert(z.tex + z.inflightTex <= Zone::kTextureBudget);
    assert(zone.chunkLod(0) == 1 && !syncs);
    if (warm) {
        assert(!z.resident[1] && !z.warm[1] && zone.loadsQueued() == 1);
    } else {
        assert(z.resident[1] && zone.loadsQueued() == 0);
    }
}

static void finishRead(Zone& zone, unsigned job) {
    auto& j = zone.impl_->jobs[job];
    assert(j.state == Impl::Queued);
    j.model.allocate(j.lod ? 28 : 64);
    j.state = Impl::Done;
    assert(zone.update({}));
    fence(zone);
}

// Two visible meshes leave no room for a swap. With the view fixed the zone
// must settle, let the background fill run and keep what that fill read.
static void settledSwap(bool textures) {
    profile(true, false);
    Zone zone;
    auto& z = plan(zone, 3);
    zone.setCamera({}, {0, 1, 0});
    resident(z, 0, true);
    resident(z, 1, false);
    z.order[0] = 0;
    z.order[1] = 1;
    z.order[2] = 2;
    z.numOrder = 3;
    z.inCone[0] = z.inCone[1] = true;
    for (int i : {1, 2}) {
        z.chunks[i].min[1] = i == 1 ? 40 : -50;
        z.chunks[i].max[1] = i == 1 ? 50 : -40;
    }
    // Behind the camera, and small enough for the space the swap cannot use.
    z.desired[2] = true;
    z.choice[2] = 1;
    z.chunks[2].lowSize = z.chunks[2].lowDraws = z.chunks[2].lowGeom = z.chunks[2].lowTex = 1;
    if (textures) {
        z.chunks[0].tex = 32;
        z.chunks[1].tex = Zone::kTextureBudget - 32;
    } else {
        z.chunks[1].geom = Zone::kGeometryBudget - 64;
    }
    assert(zone.update({}) && !zone.loading());
    assert(zone.loadsQueued() == 1 && z.jobs[0].chunk == 2 && z.jobs[0].lod == 1);
    finishRead(zone, 0);
    for (int i = 0; i < 130; ++i) {
        assert(zone.update({}) && !zone.loading() && zone.loadsQueued() == 1);
        assert(zone.chunkLod(0) == 1 && zone.chunkLod(1) == 0 && zone.chunkLod(2) == 1);
        fence(zone);
    }
    // Turn until the large mesh can leave. The upgrade must be tried again.
    z.inCone[1] = false;
    zone.setCamera({}, {0, -1, 0});
    assert(zone.update({}) && zone.loading() && zone.loadsQueued() == 2 && !z.resident[1]);
    assert(z.jobs[0].chunk == 0 && z.jobs[0].lod == 0 && zone.chunkLod(0) == 1);
    finishRead(zone, 0);
    assert(zone.chunkLod(0) == 0 && !zone.loading() && !syncs);
}

// The cell's detail upgrade is considered before a missing mesh farther out.
// It must leave room for that mesh, while a step down to far must not wait.
static void coverageReserve(bool demotion) {
    profile(true, false);
    Zone zone;
    auto& z = plan(zone, 3);
    resident(z, 0, !demotion);
    resident(z, 2, false);
    z.cell = 0;
    z.planDist = tt::render::activeQuality().drawDistance;
    z.planNear = tt::render::activeQuality().lodNear;
    z.choice[0] = demotion;
    z.choice[1] = 1;
    z.desired[1] = true;
    auto& hole = z.chunks[1];
    hole.lowSize = hole.lowDraws = 1;
    hole.lowGeom = demotion ? 40 : 11;
    for (int i = 0; i < 3; ++i) { z.order[i] = i; z.inCone[i] = true; }
    z.numOrder = 3;
    z.chunks[2].geom = Zone::kGeometryBudget - 80;
    assert(zone.update({}) && zone.loading() && zone.loadsQueued() == 1);
    assert(z.jobs[0].chunk == (demotion ? 0 : 1) && z.jobs[0].lod == 1);
    finishRead(zone, 0);
    assert(zone.update({}));
    if (demotion) {
        assert(zone.chunkLod(0) == 1 && zone.loadsQueued() == 2 && z.jobs[0].chunk == 1);
        finishRead(zone, 0);
        assert(zone.chunkLod(1) == 1);
    } else {
        assert(zone.chunkLod(1) == 1 && !zone.loading() && zone.loadsQueued() == 1);
        z.chunks[2].geom -= 64; // space returns with the view unchanged
        assert(zone.update({}) && zone.loadsQueued() == 2 && z.jobs[0].chunk == 0);
        finishRead(zone, 0);
        assert(zone.chunkLod(0) == 0);
    }
    assert(!zone.loading() && !syncs);
}

enum class Pressure { Normal, LowLinear, NoSavings, OverReserve };

// Only 30 bytes remain. Replacing 64 with 40 leaves 54, enough for the
// missing 50, but neither read fits alongside the visible near mesh.
static void coverageOverlap(bool textures, Pressure scenario) {
    profile(true, false);
    Zone zone;
    auto& z = plan(zone, 4);
    resident(z, 0, false);
    resident(z, 2, false);
    for (unsigned i = 0; i < 4; ++i) {
        z.order[z.numOrder++] = i;
        z.desired[i] = true;
        z.inCone[i] = i != 3;
        z.choice[i] = i != 2;
    }
    z.card[1] = true;
    auto& step = z.chunks[0];
    auto& hole = z.chunks[1];
    auto& fill = z.chunks[3];
    hole.lowSize = hole.lowDraws = fill.lowSize = fill.lowDraws = 1;
    fill.lowGeom = fill.lowTex = 1;
    const unsigned budget = textures ? Zone::kTextureBudget : Zone::kGeometryBudget;
    auto& pressure = textures ? z.chunks[2].tex : z.chunks[2].geom;
    const unsigned extra = scenario == Pressure::OverReserve ? 2u << 20 : 0;
    pressure = budget - extra - 64 - 30;
    step.geom = step.tex = 0;
    step.lowGeom = step.lowTex = 0;
    (textures ? step.tex : step.geom) = extra + 64;
    (textures ? step.lowTex : step.lowGeom) = extra + (scenario == Pressure::NoSavings ? 64 : 40);
    (textures ? hole.lowTex : hole.lowGeom) = 50;
    if (scenario == Pressure::NoSavings || scenario == Pressure::OverReserve) {
        // Nothing can help. The card and background fill must still advance.
        assert(zone.update({}) && !zone.loading() && !zone.cardPending());
        assert(zone.loadsQueued() == 1 && z.jobs[0].chunk == 3);
        finishRead(zone, 0);
        for (int i = 0; i < 130; ++i) {
            assert(zone.update({}) && !zone.loading() && !zone.cardPending());
            assert(zone.loadsQueued() == 1 && z.resident[3] && !z.resident[1]);
            fence(zone);
        }
        pressure -= 120;
        assert(zone.update({}) && zone.loading() && zone.cardPending());
        assert(z.jobs[0].chunk == 1 && z.jobs[0].state == Impl::Queued);
        return;
    }
    if (scenario == Pressure::LowLinear) {
        linearCapacity = tt::render::allocated + kFarHeadroom + 39;
        assert(zone.update({}) && !zone.loading() && !zone.cardPending());
        assert(!zone.loadsQueued() && zone.chunkLod(0) == 0);
        linearCapacity = 24u << 20; // only the free linear space changes
    }
    assert(zone.update({}) && zone.loading() && zone.cardPending());
    auto& job = z.jobs[0];
    assert(zone.loadsQueued() == 1 && job.chunk == 0 && job.lod == 1);
    assert(zone.update({}) && zone.chunkLod(0) == 0);
    assert((textures ? z.inflightTex : z.inflightGeom) == 30);
    assert(z.geom + z.inflightGeom <= Zone::kGeometryBudget);
    assert(z.tex + z.inflightTex <= Zone::kTextureBudget);
    draw(zone);
    job.model.allocate(40);
    job.state = Impl::Done;
    assert(zone.update({}) && zone.chunkLod(0) == 1 && zone.cardPending());
    assert(zone.update({}) && z.retiredBytes == 64 && zone.loadsQueued() == 1);
    assert((textures ? z.inflightTex : z.inflightGeom) == 54);
    fence(zone);
    assert(zone.update({}) && zone.loadsQueued() == 2 && job.chunk == 1);
    finishRead(zone, 0);
    assert(zone.chunkLod(1) == 1 && !zone.loading() && !zone.cardPending());
    assert(zone.loadsQueued() == 3 && job.chunk == 3);
    finishRead(zone, 0);
    assert(zone.chunkLod(3) == 1 && !syncs);
}

// A failed first read must not permanently suppress the swap that retries it.
// The retry timer clears the failure flags, and the settlement cached while
// the read was down has to be reconsidered with them (QA-20261119-1546 item 1).
static void failedReadRetry(bool textures) {
    profile(true, false);
    Zone zone;
    auto& z = plan(zone, 4);
    resident(z, 0, false);
    resident(z, 2, false);
    for (unsigned i = 0; i < 3; ++i) {
        z.order[z.numOrder++] = i;
        z.desired[i] = true;
        z.inCone[i] = true;
        z.choice[i] = i != 2;
    }
    z.desired[3] = false; // the background fill stays out of this plan
    z.card[1] = true;
    auto& step = z.chunks[0];
    auto& hole = z.chunks[1];
    hole.lowSize = hole.lowDraws = 1;
    const unsigned budget = textures ? Zone::kTextureBudget : Zone::kGeometryBudget;
    auto& pressure = textures ? z.chunks[2].tex : z.chunks[2].geom;
    pressure = budget - 64 - 30;
    step.geom = step.tex = 0;
    step.lowGeom = step.lowTex = 0;
    (textures ? step.tex : step.geom) = 64;
    (textures ? step.lowTex : step.lowGeom) = 40;
    (textures ? hole.lowTex : hole.lowGeom) = 50;
    // The hole's first read fails before the first update. The step down that
    // would make room for it settles while the failure excludes the hole.
    auto& job = z.jobs[0];
    job.chunk = 1;
    job.lod = 1;
    job.state = Impl::Failed;
    assert(zone.update({}) && z.failed[1] && z.settled[0] && !zone.loadsQueued());
    fence(zone);
    // Once the retry timer expires the step down must queue again: 30 bytes
    // free plus the 24 it releases cover the 50-byte hole with 4 to spare.
    bool queued = false;
    for (int i = 0; i < 60 && !queued; ++i) {
        assert(zone.update({}));
        fence(zone);
        queued = job.state == Impl::Queued && job.chunk == 0 && job.lod == 1;
    }
    assert(queued && !z.failed[1] && zone.loading() && zone.cardPending());
    // Publish the step down; the hole read follows and completes first coverage.
    job.model.allocate(40);
    job.state = Impl::Done;
    assert(zone.update({}) && zone.chunkLod(0) == 1);
    fence(zone);
    for (int i = 0; i < 10 && job.state != Impl::Queued; ++i) {
        assert(zone.update({}));
        fence(zone);
    }
    assert(job.state == Impl::Queued && job.chunk == 1 && job.lod == 1);
    finishRead(zone, 0);
    assert(zone.chunkLod(1) == 1 && !zone.loading() && !zone.cardPending() && !syncs);
}

// An unrelated pending read must not settle a swap that still fits once it
// finishes, and the card must stay up until the hole it guards is covered
// (QA-20261119-1546 item 2).
static void pendingReadKeepsCard(bool textures) {
    profile(true, false);
    Zone zone;
    auto& z = plan(zone, 4);
    resident(z, 0, false);
    resident(z, 2, false);
    for (unsigned i = 0; i < 4; ++i) {
        z.order[z.numOrder++] = i;
        z.desired[i] = true;
        z.inCone[i] = i != 3;
        z.choice[i] = i != 2;
    }
    z.card[1] = true;
    auto& step = z.chunks[0];
    auto& hole = z.chunks[1];
    auto& fill = z.chunks[3];
    hole.lowSize = hole.lowDraws = fill.lowSize = fill.lowDraws = 1;
    fill.lowGeom = fill.lowTex = 1;
    const unsigned budget = textures ? Zone::kTextureBudget : Zone::kGeometryBudget;
    auto& pressure = textures ? z.chunks[2].tex : z.chunks[2].geom;
    pressure = budget - 64 - 30;
    step.geom = step.tex = 0;
    step.lowGeom = step.lowTex = 0;
    (textures ? step.tex : step.geom) = 64;
    (textures ? step.lowTex : step.lowGeom) = 40;
    (textures ? hole.lowTex : hole.lowGeom) = 50;
    // A one-byte background read holds the loader across several updates.
    auto& job = z.jobs[0];
    job.chunk = 3;
    job.lod = 1;
    job.state = Impl::Queued;
    for (int i = 0; i < 5; ++i) {
        assert(zone.update({}) && zone.loading() && zone.cardPending());
        assert(!zone.loadsQueued() && job.state == Impl::Queued);
        fence(zone);
    }
    // The swap fits once that read finishes: 29 bytes free plus the 24 the
    // step down releases cover the 50-byte hole with 3 to spare.
    finishRead(zone, 0);
    assert(zone.loadsQueued() == 1 && job.chunk == 0 && job.lod == 1 && job.state == Impl::Queued);
    assert(zone.loading() && zone.cardPending());
    job.model.allocate(40);
    job.state = Impl::Done;
    assert(zone.update({}) && zone.chunkLod(0) == 1);
    fence(zone);
    for (int i = 0; i < 10 && job.state != Impl::Queued; ++i) {
        assert(zone.update({}));
        fence(zone);
    }
    assert(job.state == Impl::Queued && job.chunk == 1 && job.lod == 1);
    finishRead(zone, 0);
    assert(zone.chunkLod(1) == 1 && !zone.loading() && !zone.cardPending() && !syncs);
}

// A visible read in flight counts against the savings a step down releases.
// Omitting its bytes settled the swap and dropped the card over a hole the
// swap would have filled (QA-20261119-1842 finding 1).
static void inflightBytesKeepsCard(bool textures) {
    profile(true, false);
    Zone zone;
    auto& z = plan(zone, 4);
    resident(z, 0, false);
    resident(z, 2, false);
    for (unsigned i = 0; i < 4; ++i) {
        z.order[z.numOrder++] = i;
        z.desired[i] = true;
        z.inCone[i] = true;
        z.choice[i] = i != 2;
    }
    z.card[1] = true; // the held read stays out of the card set
    auto& step = z.chunks[0];
    auto& hole = z.chunks[1];
    auto& fill = z.chunks[3];
    hole.lowSize = hole.lowDraws = fill.lowSize = fill.lowDraws = 1;
    fill.lowGeom = fill.lowTex = 20;
    const unsigned budget = textures ? Zone::kTextureBudget : Zone::kGeometryBudget;
    auto& pressure = textures ? z.chunks[2].tex : z.chunks[2].geom;
    pressure = budget - 64 - 50;
    step.geom = step.tex = 0;
    step.lowGeom = step.lowTex = 0;
    (textures ? step.tex : step.geom) = 64;
    (textures ? step.lowTex : step.lowGeom) = 40;
    (textures ? hole.lowTex : hole.lowGeom) = 50;
    // A 20-byte visible read for chunk 3 holds the loader across updates.
    auto& job = z.jobs[0];
    job.chunk = 3;
    job.lod = 1;
    job.state = Impl::Queued;
    for (int i = 0; i < 5; ++i) {
        assert(zone.update({}) && zone.loading() && zone.cardPending());
        assert(!zone.loadsQueued() && job.state == Impl::Queued);
        assert(!z.settled[0] && !z.settled[1]);
        fence(zone);
    }
    // The swap fits once that read finishes: 30 bytes free plus the 24 the
    // step down releases cover the 50-byte hole with 4 to spare.
    finishRead(zone, 0);
    assert(zone.loadsQueued() == 1 && job.chunk == 0 && job.lod == 1 && job.state == Impl::Queued);
    assert(zone.loading() && zone.cardPending());
    job.model.allocate(40);
    job.state = Impl::Done;
    assert(zone.update({}) && zone.chunkLod(0) == 1);
    fence(zone);
    for (int i = 0; i < 10 && job.state != Impl::Queued; ++i) {
        assert(zone.update({}));
        fence(zone);
    }
    assert(job.state == Impl::Queued && job.chunk == 1 && job.lod == 1);
    finishRead(zone, 0);
    assert(zone.chunkLod(1) == 1 && !zone.loading() && !zone.cardPending() && !syncs);
}

// Retired meshes return their linear bytes at the next fence. The low linear
// branch must wait for that fence instead of settling a swap the fence would
// allow (QA-20261119-1842 finding 2).
static void retiredSwapWaitsForFence(bool textures) {
    profile(true, false);
    Zone zone;
    auto& z = plan(zone, 4);
    resident(z, 0, false);
    resident(z, 2, false);
    resident(z, 3, true);
    for (unsigned i = 0; i < 4; ++i) {
        z.order[z.numOrder++] = i;
        z.desired[i] = true;
        z.inCone[i] = true;
        z.choice[i] = (i == 2 || i == 3) ? 0 : 1;
    }
    z.card[1] = true;
    auto& step = z.chunks[0];
    auto& hole = z.chunks[1];
    hole.lowSize = hole.lowDraws = 1;
    const unsigned budget = textures ? Zone::kTextureBudget : Zone::kGeometryBudget;
    auto& pressure = textures ? z.chunks[2].tex : z.chunks[2].geom;
    pressure = budget - 160;
    step.geom = step.tex = 0;
    step.lowGeom = step.lowTex = 0;
    (textures ? step.tex : step.geom) = 64;
    (textures ? step.lowTex : step.lowGeom) = 40;
    (textures ? hole.lowTex : hole.lowGeom) = 50;
    z.chunks[3].tex = 64; // the near replacement charges both pools alike
    // The GPU still reads chunk 3's far mesh when its near replacement
    // publishes, so the old allocation waits on the retire list.
    z.submitted[3] = true;
    z.models[3].submitted = tt::render::epoch;
    auto& job = z.jobs[0];
    job.chunk = 3;
    job.lod = 0;
    job.model.allocate(64);
    job.state = Impl::Done;
    // One byte below the far headroom plus the step down. The retired 28
    // bytes cover the difference once the fence releases them.
    linearCapacity = tt::render::allocated + kFarHeadroom + 39;
    for (int i = 0; i < 2; ++i) {
        assert(zone.update({}) && zone.loading() && zone.cardPending());
        assert(z.retiredBytes == 28 && z.retiredCount == 1);
        assert(!z.settled[0] && !z.settled[1] && !zone.loadsQueued() && !syncs);
    }
    // The fence releases the retired bytes and the swap queues.
    fence(zone);
    assert(zone.update({}) && zone.loading() && zone.cardPending());
    assert(zone.loadsQueued() == 1 && job.chunk == 0 && job.lod == 1 && job.state == Impl::Queued);
    job.model.allocate(40);
    job.state = Impl::Done;
    assert(zone.update({}) && zone.chunkLod(0) == 1);
    fence(zone);
    for (int i = 0; i < 10 && job.state != Impl::Queued; ++i) {
        assert(zone.update({}));
        fence(zone);
    }
    assert(job.state == Impl::Queued && job.chunk == 1 && job.lod == 1);
    finishRead(zone, 0);
    assert(zone.chunkLod(1) == 1 && !zone.loading() && !zone.cardPending() && !syncs);
    linearCapacity = 24u << 20;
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

// A pan can expose a large cover mesh between replans. It must not
// consume the last triangles needed by a smaller planned foreground mesh.
static void foregroundAdmission() {
    for (bool newer : {false, true}) {
        profile(newer, true);
        Zone zone;
        auto& z = plan(zone, 3);
        zone.setCamera({}, {0, 1, 0});
        resident(z, 0, false);
        resident(z, 1, true);
        resident(z, 2, true);
        z.cell = 0;
        z.inCone[0] = z.inCone[2] = true;
        z.choice[1] = z.choice[2] = 1;
        z.chunks[0].tris = Zone::kTriangleBudget - 100;
        for (int i : {1, 2}) {
            auto& c = z.chunks[i];
            c.min[1] = 40;
            c.max[1] = i == 1 ? 70 : 45;
            c.lowTris = i == 1 ? 90 : 40;
        }
        tt::render::Renderer r;
        zone.draw(r, {});
        assert(z.drawnLast[0] && !z.drawnLast[1] && z.drawnLast[2]);
        assert(zone.triangles() == Zone::kTriangleBudget - 60 && zone.drawCalls() == 2);
        fence(zone);
    }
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
    coneEdges();
    batchCulling();
    foregroundAdmission();
    coveredDeparture();
    uploadBudget(false, true, true);
    uploadBudget(false, true, true, true);
    uploadBudget(false, true, false); // startup and facility rooms
    uploadBudget(false, false, true);
    uploadBudget(false, false, false);
    uploadBudget(true, false, true);
    uploadBudget(true, true, false);
    uploadBudget(true, true, true);
    for (bool fast : {false, true}) {
        stoppedClock(false, fast);
        stoppedClock(true, fast);
    }
    for (bool newer : {false, true}) for (bool fast : {false, true}) {
        reloadedZone(newer, fast);
        blockingAllowance(newer, fast);
    }
    cardReveal();
    interruptedUpload(false);
    interruptedUpload(true);
    uploadPriority();
    deferredNear();
    profile(false, false);
    std::puts("Zone uploads: repeated updates, stopped clock, blocking load and coverage priority PASS");
    prepareMasks();
    replacement(false);
    replacement(true);
    for (bool textures : {false, true}) {
        swapBudget(false, textures);
        swapBudget(true, textures);
        settledSwap(textures);
        for (auto scenario : {Pressure::Normal, Pressure::LowLinear, Pressure::NoSavings, Pressure::OverReserve})
            coverageOverlap(textures, scenario);
    }
    coverageReserve(false);
    coverageReserve(true);
    std::puts("Zone pressure: settled swaps, background fill, retries and coverage reserve PASS");
    saturation(true);
    saturation(false);
    coverOrder(false, false);
    coverOrder(false, true);
    coverOrder(true, true);
    for (bool textures : {false, true}) failedReadRetry(textures);
    for (bool textures : {false, true}) pendingReadKeepsCard(textures);
    for (bool textures : {false, true}) inflightBytesKeepsCard(textures);
    for (bool textures : {false, true}) retiredSwapWaitsForFence(textures);
    assert(!tt::render::allocated);
    std::puts("Zone GPU lifetime: two eyes, replacement charges, eight retirements and ninth eviction PASS");
}
