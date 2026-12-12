#include "core/gpu_sync.h"

#include "core/log.h"
#include "core/profile.h"

// citro3d's own wait for its gx command queue (renderqueue.c; not in the public headers).
// gxCmdQueueWait returns at once when the queue is not running, and the queue runs only
// from C3D_FrameEnd until the GPU finishes, so this is safe inside and outside a frame.
extern "C" void C3Di_RenderQueueWaitDone(void);

namespace tt::gpu {
namespace {
volatile bool gVblankLive = true;
bool gHaveBegin = false;
u32 gLastBegin = 0; // C3D_FrameCounter(0) when the previous frame began
}

bool vblankLive() { return gVblankLive; }
void setVblankLive(bool live) { gVblankLive = live; }

__attribute__((noinline)) void frameSync() {
    if (!vblankLive()) return;
    const uint64_t t0 = svcGetSystemTick();
    C3Di_RenderQueueWaitDone();
    C3D_FrameSync();
    prof::noteSync(svcGetSystemTick() - t0, reinterpret_cast<uintptr_t>(__builtin_return_address(0)));
}

bool frameBegin(u8 flags) {
    if (gHaveBegin && vblankLive()) {
        while (C3D_FrameCounter(0) == gLastBegin && vblankLive()) gspWaitForAnyEvent();
    }
    const bool ok = C3D_FrameBegin(flags);
    gLastBegin = C3D_FrameCounter(0);
    gHaveBegin = true;
    return ok;
}

bool joinBounded(Thread t, const char* name, u64 timeoutNs) {
    if (!t) return true;
    const Result rc = threadJoin(t, gVblankLive ? U64_MAX : timeoutNs);
    if (R_FAILED(rc)) {
        TT_LOG("exit: %s thread did not stop in %u ms (0x%08lX); leaving it", name,
               unsigned(timeoutNs / 1000000ULL), (unsigned long)rc);
        tt::log::flush();
        return false;
    }
    threadFree(t);
    return true;
}

} // namespace tt::gpu
