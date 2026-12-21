#include "core/gpu_sync.h"

#include "core/log.h"
#include "core/profile.h"

// Internal to citro3d 1.7.1. This waits for the GX queue, then clears
// it. Only call it after submission, never during command recording.
extern "C" void C3Di_RenderQueueWaitDone(void);

namespace tt::gpu {
namespace {
volatile bool gVblankLive = true;
bool gHaveBegin = false;
bool gHighFrameRate = false;
FramePacing gPacing;
u32 gLastBegin = 0;
bool gSubmitted = false;
// Main-thread joins only. A timed-out reader still owns its file handle.
bool gLeftWorker = false;
}

bool vblankLive() { return gVblankLive; }
void setVblankLive(bool live) { gVblankLive = live; }
bool highFrameRate() { return gHighFrameRate; }
FramePacing takeFramePacing() {
    const auto result = gPacing;
    gPacing = {};
    return result;
}
void setHighFrameRate(bool enabled) {
    if (gHighFrameRate == enabled) return;
    gHighFrameRate = enabled;
    gPacing = {};
}

bool frameBegin() {
    // At C3D_FrameRate(60) the counter advances every vblank. Wait out the
    // first tick only if it hasn't happened yet. SYNCDRAW waits for the next
    // tick and the previous GPU submission. A slight overrun thus costs three
    // ticks instead of rounding up to the next even tick at four.
    // At 60 fps SYNCDRAW alone paces the submission. Never skip the GPU fence.
    while (!gHighFrameRate && vblankLive() && gHaveBegin && C3D_FrameCounter(0) == gLastBegin)
        gspWaitForAnyEvent();
    if (!vblankLive() || !C3D_FrameBegin(C3D_FRAME_SYNCDRAW)) return false;
    gSubmitted = false;
    const u32 current = C3D_FrameCounter(0);
    if (gHaveBegin) {
        const u32 span = current - gLastBegin;
        ++gPacing.intervals;
        if (span > (gHighFrameRate ? 1u : 2u)) {
            ++gPacing.missed;
            prof::noteLate(span);
        }
        if (span > gPacing.longest) gPacing.longest = span;
    }
    gLastBegin = current;
    gHaveBegin = true;
    return true;
}

void frameEnd() {
    C3D_FrameEnd(0);
    ++gPacing.submitted;
    gSubmitted = true;
}

static inline void finishSubmission(bool waitForRefresh, [[maybe_unused]] uintptr_t caller) {
    if (!vblankLive() || !gSubmitted) return;
#if TT_PROFILE
    const uint64_t t0 = svcGetSystemTick();
#endif
    C3Di_RenderQueueWaitDone();
    gSubmitted = false;
    if (waitForRefresh && vblankLive()) C3D_FrameSync();
#if TT_PROFILE
    const u64 ticks = svcGetSystemTick() - t0;
    prof::noteSync(ticks, caller);
    if (!waitForRefresh && ticks >= 3 * (SYSCLOCK_ARM11 / 1000))
        TT_LOG("load: GPU fence %lu ms", static_cast<unsigned long>(ticks / (SYSCLOCK_ARM11 / 1000)));
#endif
}

__attribute__((noinline)) void frameSync() {
    finishSubmission(true, reinterpret_cast<uintptr_t>(__builtin_return_address(0)));
}

__attribute__((noinline)) void fenceForZoneLoad() {
    // Load during the rest of this refresh. At 30 fps frameBegin still
    // waits out the first tick if needed before its SYNCDRAW wait.
    finishSubmission(false, reinterpret_cast<uintptr_t>(__builtin_return_address(0)));
}

bool allWorkersJoined() { return !gLeftWorker; }

bool joinBounded(Thread t, const char* name, u64 timeoutNs) {
    if (!t) return true;
#if TT_PROFILE
    const u64 t0 = svcGetSystemTick();
#endif
    const Result rc = threadJoin(t, gVblankLive ? U64_MAX : timeoutNs);
    if (R_FAILED(rc)) {
        gLeftWorker = true;
        TT_LOG("exit: %s thread did not stop in %u ms (0x%08lX); leaving it", name,
               unsigned(timeoutNs / 1000000ULL), (unsigned long)rc);
        tt::log::flush();
        return false;
    }
    threadFree(t);
#if TT_PROFILE
    const u64 ticks = svcGetSystemTick() - t0;
    if (ticks >= 3 * (SYSCLOCK_ARM11 / 1000))
        TT_LOG("load: waited %lu ms for %s", static_cast<unsigned long>(ticks / (SYSCLOCK_ARM11 / 1000)), name);
#endif
    return true;
}

} // namespace tt::gpu
