// Drive the actual 3DS wrappers with simulated vblank and queue events.
#include "core/gpu_sync.h"
#include "core/log.h"
#include "core/profile.h"
#include <cassert>

namespace {
u32 tick = UINT32_MAX - 1;
u32 queueTicks;
unsigned fences, vblanks, unrelated;
bool recording, pending, suspendAtWait, rejectBegin;
}

void tt::log::write(const char*, ...) {}
void tt::log::flush() {}
#if TT_PROFILE
void tt::prof::noteSync(uint64_t, uintptr_t) {}
void tt::prof::noteLate(uint32_t) {}
#endif
u64 svcGetSystemTick() { return tick; }
u32 C3D_FrameCounter(int screen) { assert(screen == 0); return tick; }
void gspWaitForAnyEvent() {
    assert(tt::gpu::vblankLive());
    if (suspendAtWait) tt::gpu::setVblankLive(false);
    else if (unrelated) --unrelated;
    else ++tick;
}
bool C3D_FrameBegin(unsigned flags) {
    assert(flags == C3D_FRAME_SYNCDRAW && tt::gpu::vblankLive() && !recording);
    if (rejectBegin) return false;
    ++tick;
    pending = false;
    recording = true;
    return true;
}
void C3D_FrameEnd(unsigned flags) {
    assert(!flags && recording);
    recording = false;
    pending = true;
}
extern "C" void C3Di_RenderQueueWaitDone() {
    assert(tt::gpu::vblankLive() && pending && !recording);
    ++fences;
    tick += queueTicks;
    queueTicks = 0;
    pending = false;
}
void C3D_FrameSync() {
    assert(tt::gpu::vblankLive() && !pending && !recording);
    ++vblanks;
    ++tick;
}

// Start with a loading card being recorded. Exercise both settings at
// submission, retirement and first draw, including changes between them.
static void checkZoneFence(unsigned rates, u32 draw, u32 drain, u32 load) {
    namespace gpu = tt::gpu;
    gpu::setHighFrameRate(rates & 1);
    const u32 start = tick;
    const auto oldFences = fences, oldVblanks = vblanks;
    tick += draw;
    gpu::frameEnd();
    gpu::setHighFrameRate(rates & 2);
    queueTicks = drain;
    gpu::fenceForZoneLoad();
    assert(!pending && !recording && tick - start == draw + drain);
    gpu::fenceForZoneLoad();
    gpu::frameSync(); // The old zone's assets share the completed fence.
    assert(fences == oldFences + 1 && vblanks == oldVblanks);
    tick += load;
    const bool high = rates & 4;
    gpu::setHighFrameRate(high);
    gpu::takeFramePacing();
    assert(gpu::frameBegin());
    const u32 elapsed = draw + drain + load;
    const u32 target = high ? 1 : 2;
    const u32 span = elapsed + 1 < target ? target : elapsed + 1;
    assert(recording && tick - start == span);
    const auto pacing = gpu::takeFramePacing();
    assert(pacing.intervals == 1 && pacing.longest == span && pacing.missed == (span > target));
}

// Trolley handoff retires the game, the outgoing mascot on the next
// update, and the purchase room on exit. Nested shutdowns share each wait.
static void checkTrolleyFences(bool high) {
    namespace gpu = tt::gpu;
    gpu::setHighFrameRate(high);
    gpu::takeFramePacing();
    const unsigned before = fences, waits = vblanks;
    for (int i = 0; i < 3; ++i) {
        gpu::frameEnd();
        gpu::fenceForZoneLoad();
        assert(!pending && !recording);
        gpu::frameSync();
        assert(gpu::frameBegin());
    }
    const auto result = gpu::takeFramePacing();
    assert(result.submitted == 3);
    assert(result.intervals == 3 && !result.missed && result.longest == (high ? 1u : 2u));
    assert(fences == before + 3 && vblanks == waits);
}

int main() {
    namespace gpu = tt::gpu;
    gpu::fenceForZoneLoad();
    gpu::frameSync();
    assert(gpu::frameBegin() && tick == UINT32_MAX);
    unrelated = 4;
    for (u32 elapsed = 0; elapsed < 10; ++elapsed) {
        const auto start = tick;
        gpu::frameSync(); // No queue clear inside a frame.
        gpu::frameEnd();
        tick += elapsed;
        assert(gpu::frameBegin());
        assert(tick - start == (elapsed ? elapsed + 1 : 2));
    }
    assert(!unrelated && !fences && !vblanks);
    gpu::frameEnd();
    const auto start = tick;
    gpu::frameSync();
    gpu::frameSync(); // A second asset owner shares the completed fence.
    assert(fences == 1 && vblanks == 1);
    assert(gpu::frameBegin() && tick - start == 2);
    gpu::frameEnd();
    suspendAtWait = true;
    assert(!gpu::frameBegin());
    gpu::frameSync();
    assert(!gpu::frameBegin() && pending && fences == 1);
    suspendAtWait = false;
    gpu::setVblankLive(true);
    assert(gpu::frameBegin() && !pending && tick - start == 4);
    gpu::frameEnd();
    assert(gpu::takeFramePacing().submitted > 0);
    rejectBegin = true;
    assert(!gpu::frameBegin() && pending);
    assert(!gpu::takeFramePacing().submitted);
    gpu::frameSync(); // A rejected begin cannot consume the last fence.
    assert(!pending && fences == 2 && vblanks == 2);
    rejectBegin = false;
    gpu::setHighFrameRate(true);
    assert(gpu::highFrameRate());
    assert(!gpu::takeFramePacing().submitted);
    assert(gpu::frameBegin());
    assert(!gpu::takeFramePacing().submitted); // No end yet.
    for (unsigned i = 0; i < 3600; ++i) {
        const u32 prior = tick;
        gpu::frameEnd();
        if (i == 30) ++tick; // force exactly one missed refresh
        assert(gpu::frameBegin());
        assert(tick - prior == (i == 30 ? 2u : 1u));
    }
    const auto pacing = gpu::takeFramePacing();
    assert(pacing.submitted == 3600);
    assert(pacing.intervals == 3600 && pacing.missed == 1 && pacing.longest == 2);
    assert(gpu::takeFramePacing().intervals == 0);
    gpu::frameEnd();
    gpu::setVblankLive(false);
    assert(!gpu::frameBegin() && pending);
    gpu::setVblankLive(true);
    rejectBegin = true;
    assert(!gpu::frameBegin() && pending);
    rejectBegin = false;
    gpu::frameSync();
    gpu::frameSync();
    assert(fences == 3 && vblanks == 3 && !pending);
    assert(gpu::frameBegin());
    gpu::fenceForZoneLoad(); // No queue clear during recording.
    assert(fences == 3 && vblanks == 3);
    const u32 card = tick;
    gpu::frameEnd();
    gpu::setVblankLive(false);
    gpu::fenceForZoneLoad();
    assert(pending && fences == 3 && vblanks == 3);
    gpu::setVblankLive(true);
    gpu::fenceForZoneLoad();
    gpu::frameSync(); // Old zone unloading shares this fence.
    assert(!pending && fences == 4 && vblanks == 3 && tick == card);
    assert(gpu::frameBegin() && tick - card == 1);
    gpu::frameEnd();
    const u32 back = tick;
    gpu::setHighFrameRate(false);
    gpu::setVblankLive(false);
    gpu::fenceForZoneLoad();
    assert(!gpu::frameBegin() && pending && tick == back);
    gpu::setVblankLive(true);
    gpu::fenceForZoneLoad();
    assert(!pending && fences == 5 && vblanks == 3 && tick == back);
    assert(gpu::frameBegin() && tick - back == 2);
    checkTrolleyFences(true);
    checkTrolleyFences(false);
    for (unsigned rates = 0; rates < 8; ++rates)
        for (u32 draw = 0; draw <= 1; ++draw)
            for (u32 drain = 0; drain <= 2; ++drain)
                for (u32 load = 0; load <= 2; ++load)
                    checkZoneFence(rates, draw, drain, load);
    gpu::frameEnd();
    assert(gpu::joinBounded(&tick, "finished") && gpu::allWorkersJoined());
    gpu::setVblankLive(false);
    mockJoinResult = -1;
    assert(!gpu::joinBounded(&tick, "busy") && !gpu::allWorkersJoined());
    mockJoinResult = 0;
    assert(gpu::joinBounded(&tick, "later") && !gpu::allWorkersJoined());
}
