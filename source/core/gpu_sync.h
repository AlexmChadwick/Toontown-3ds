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

// GPU fence: waits until the GPU has run every submitted command list (the previous frame's,
// which C3D_FrameEnd queued), then for the next vblank. Returns at once while VBlank is not
// delivered (suspended / closing); skipping the fence at exit is safe: nothing is drawn any
// more and the process is ending. On the 3DS the time spent and the caller go to the
// profiler, so a hitch line names the sync that cost the frame.
//
// Before the frame pacing change this was a bare C3D_FrameSync() at C3D_FrameRate(30), which
// waited for the next even vblank: usually, but not provably, after the GPU finished.
#ifdef __3DS__
void frameSync();

// C3D_FrameBegin(flags) at most once per two vblanks. main.cpp sets C3D_FrameRate(60), so
// citro3d's frame counter moves every vblank; this waits for one vblank after the previous
// frame began, and C3D_FrameBegin's SYNCDRAW waits for the next. A frame that fits 33.3 ms
// stays at 30 fps. One that runs over shows after three vblanks (50 ms, 20 fps): at
// C3D_FrameRate(30) the counter moved only on every second vblank, so any overrun cost four
// (66.7 ms, 15 fps). Every C3D_FrameBegin in the game goes through here.
bool frameBegin(u8 flags);

// "frameSync", "frameBegin" or "no": which GPU wait the main thread is in (for the watchdog).
const char* waitName();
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
