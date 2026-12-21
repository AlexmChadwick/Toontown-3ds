#pragma once
// Exit-safe GPU waits and bounded thread joins.
//
// citro3d's APT hook turns its VBlank callbacks off on APTHOOK_ONSUSPEND and back on only on
// APTHOOK_ONRESTORE. HOME -> Close never restores us (APT wakes the app with WAKEUP_CANCEL /
// EXIT, no GPU right, no ONRESTORE), so C3D_FrameSync()'s frame counters never move again and
// any C3D_FrameSync() in a shutdown path waits forever: the HOME -> Close softlock.
// Use tt::gpu::frameSync() everywhere instead of C3D_FrameSync().
#include <3ds.h>
#include <citro3d.h>

namespace tt::gpu {

// False between ONSUSPEND and ONRESTORE, and from ONEXIT on. Set by main.cpp's APT hook.
// Host builds have no APT hook, so VBlank stays live and frameSync is C3D_FrameSync.
#ifdef __3DS__
bool vblankLive();
void setVblankLive(bool live);
#else
inline bool vblankLive() { return true; }
inline void setVblankLive(bool) {}
#endif

#ifdef __3DS__
// Main thread only. Pair each successful begin with one end, including both
// stereo eyes in the same frame. No draws or asset publication on a failed begin.
void setHighFrameRate(bool enabled);
struct FramePacing {
    u32 submitted = 0; // FrameEnd calls, independent of updates and stereo eyes.
    u32 intervals = 0;
    u32 missed = 0;
    u32 longest = 0;
};
FramePacing takeFramePacing();
bool highFrameRate();
[[nodiscard]] bool frameBegin();
void frameEnd();

// Fence the last submitted frame before unloading assets it might read.
// Repeated calls share that fence. Assets already referenced in a frame
// being assembled must still be retired after its submission.
void frameSync();
// After the loading card was submitted, the old zone can retire as soon
// as GX is finished. The next frameBegin still paces the card animation.
void fenceForZoneLoad();
#else
inline void frameSync() {
    if (vblankLive()) C3D_FrameSync();
}
#endif

// threadJoin that cannot hang the exit. While the app runs normally (vblankLive) it waits as
// long as it takes, exactly like before; once APT has asked us to exit (or we are suspended)
// it gives up after timeoutNs, logs, and leaves the thread (not freed: freeing a running
// thread's stack would crash it); the process exit reclaims it. Returns true if joined.
#ifdef __3DS__
bool allWorkersJoined();
bool joinBounded(Thread t, const char* name, u64 timeoutNs = 500ULL * 1000 * 1000);
#else
inline bool joinBounded(Thread t, const char*, u64 = 500ULL * 1000 * 1000) {
    if (!t) return true;
    threadJoin(t, U64_MAX);
    threadFree(t);
    return true;
}
#endif

} // namespace tt::gpu
