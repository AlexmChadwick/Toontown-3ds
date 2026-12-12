// Drive the actual 3DS wrappers with simulated vblank and queue events.
#include "core/gpu_sync.h"
#include "core/log.h"
#include "core/profile.h"
#include <cassert>

namespace {
u32 tick = UINT32_MAX - 1;
unsigned fences, vblanks, unrelated;
bool recording, pending, suspendAtWait, rejectBegin;
}

void tt::log::write(const char*, ...) {}
void tt::log::flush() {}
#if TT_PROFILE
void tt::prof::noteSync(uint64_t, uintptr_t) {}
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
    pending = false;
}
void C3D_FrameSync() {
    assert(tt::gpu::vblankLive() && !pending && !recording);
    ++vblanks;
    ++tick;
}

int main() {
    namespace gpu = tt::gpu;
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
    rejectBegin = true;
    assert(!gpu::frameBegin() && pending);
    gpu::frameSync(); // A rejected begin cannot consume the last fence.
    assert(!pending && fences == 2 && vblanks == 2);
    assert(gpu::joinBounded(&tick, "finished") && gpu::allWorkersJoined());
    gpu::setVblankLive(false);
    mockJoinResult = -1;
    assert(!gpu::joinBounded(&tick, "busy") && !gpu::allWorkersJoined());
    mockJoinResult = 0;
    assert(gpu::joinBounded(&tick, "later") && !gpu::allWorkersJoined());
}
