#include "core/gpu_sync.h"

#include "core/log.h"
#include "core/profile.h"

namespace tt::gpu {
namespace {
volatile bool gVblankLive = true;
}

bool vblankLive() { return gVblankLive; }
void setVblankLive(bool live) { gVblankLive = live; }

__attribute__((noinline)) void frameSync() {
    if (!vblankLive()) return;
#if TT_PROFILE
    const uint64_t t0 = svcGetSystemTick();
#endif
    C3D_FrameSync();
#if TT_PROFILE
    prof::noteSync(svcGetSystemTick() - t0, reinterpret_cast<uintptr_t>(__builtin_return_address(0)));
#endif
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
