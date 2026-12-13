#include "core/log.h"

#include <3ds.h>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <sys/stat.h>

namespace tt::log {

namespace {

FILE* gFile = nullptr;
// Background threads (toon loader, network) log too. gLock guards the ring buffers and the
// counters and is never held across an SD write; gIoLock serializes the writes themselves.
LightLock gLock;
LightLock gIoLock;
bool gLockReady = false;
bool gFlushEveryLine = true; // boot and exit: every line reaches the SD card before the next step
char gRing[kRingLines][kLineLength];
int gHead = 0;

// In play the lines wait in gPending and the writer thread puts them on the SD card, so no
// game thread waits for an SD write (on hardware one can take milliseconds, and a loader
// thread writing under the old shared lock held up the main thread's next line too).
constexpr u32 kPendingBytes = 64 * 1024;
constexpr u32 kWakeBytes = 4 * 1024; // wake the writer early past this; otherwise once a second
char gPending[kPendingBytes];
u32 gWritten = 0; // bytes ever queued (gPending index = value % kPendingBytes)
u32 gRead = 0;    // bytes ever handed to the SD card
u32 gDropped = 0; // lines lost to a full queue since the last note
bool gWakeSent = false;
Thread gWriter = nullptr;
LightEvent gWake;
volatile bool gWriterRun = false;

Stats gStats;

inline bool onMainThread() { return threadGetCurrent() == nullptr; } // libctru: null on main

// Hands everything queued so far to the SD card. Caller holds gIoLock.
void drainLocked() {
    LightLock_Lock(&gLock);
    const u32 from = gRead, to = gWritten, dropped = gDropped;
    gDropped = 0;
    gWakeSent = false;
    LightLock_Unlock(&gLock);
    if (gFile) {
        u32 at = from;
        while (at != to) {
            const u32 off = at % kPendingBytes;
            u32 n = to - at;
            if (n > kPendingBytes - off) n = kPendingBytes - off;
            fwrite(gPending + off, 1, n, gFile);
            at += n;
        }
        if (dropped) fprintf(gFile, "[%llu] log: dropped %lu lines (queue full)\n", osGetTime(),
                             static_cast<unsigned long>(dropped));
        fflush(gFile);
    }
    LightLock_Lock(&gLock);
    gRead = to;
    LightLock_Unlock(&gLock);
}

void writerMain(void*) {
    while (gWriterRun) {
        LightEvent_WaitTimeout(&gWake, 1000LL * 1000 * 1000);
        LightLock_Lock(&gIoLock);
        drainLocked();
        LightLock_Unlock(&gIoLock);
    }
}

void startWriter() {
    if (gWriter || !gFile) return;
    gWriterRun = true;
    // Below the main thread (0x30) and the loaders (0x31) on the app core: it runs while they
    // wait, and its SD requests are served by the FS process, not this core.
    gWriter = threadCreate(writerMain, nullptr, 16 * 1024, 0x38, 0, false);
    if (!gWriter) gWriterRun = false;
}

void stopWriter() {
    if (!gWriter) return;
    gWriterRun = false;
    LightEvent_Signal(&gWake);
    threadJoin(gWriter, U64_MAX);
    threadFree(gWriter);
    gWriter = nullptr;
}

} // namespace

void init() {
    LightLock_Init(&gLock);
    LightLock_Init(&gIoLock);
    LightEvent_Init(&gWake, RESET_ONESHOT);
    gLockReady = true;
    mkdir("sdmc:/3ds", 0777);
    mkdir("sdmc:/3ds/toontown3ds", 0777);
    gFile = fopen("sdmc:/3ds/toontown3ds/log.txt", "w");
    // Lines are formatted whole and written in one call (sync) or in queue-sized runs (writer).
    if (gFile) setvbuf(gFile, nullptr, _IONBF, 0);
}

void setFlushEveryLine(bool on) {
    if (!gLockReady) return;
    if (on) {
        stopWriter();
        LightLock_Lock(&gIoLock);
        gFlushEveryLine = true; // under gIoLock: no line can slip into the queue after the drain
        drainLocked();
        LightLock_Unlock(&gIoLock);
    } else {
        gFlushEveryLine = false;
        startWriter();
    }
}

void flush() {
    if (!gLockReady) return;
    // The watchdog, the APT hook and a panic call this. A panic can come from a thread that
    // faulted inside a write, so give up after about half a second rather than hang.
    for (int i = 0; i < 500; i++) {
        if (LightLock_TryLock(&gIoLock) == 0) {
            drainLocked();
            LightLock_Unlock(&gIoLock);
            return;
        }
        svcSleepThread(1000LL * 1000);
    }
}

void shutdown() {
    setFlushEveryLine(true);
    if (gFile) fclose(gFile);
    gFile = nullptr;
}

void write(const char* fmt, ...) {
    const bool main = onMainThread();
    const u64 t0 = main ? svcGetSystemTick() : 0;
    char line[256 + 24];
    const u64 now = osGetTime();
    const int pre = snprintf(line, sizeof(line), "[%llu] ", now);
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(line + pre, sizeof(line) - pre - 1, fmt, ap); // room for '\n'
    va_end(ap);
    if (n < 0) return;
    if (n > int(sizeof(line)) - pre - 2) n = int(sizeof(line)) - pre - 2;
    const u32 len = u32(pre + n);

    svcOutputDebugString(line + pre, n);
    line[len] = '\n';
    if (gLockReady) {
        bool sync = false;
        LightLock_Lock(&gLock);
        if (gFile && !gFlushEveryLine && gWriter) {
            if (gWritten - gRead + len + 1 <= kPendingBytes) {
                u32 off = gWritten % kPendingBytes;
                const u32 first = len + 1 < kPendingBytes - off ? len + 1 : kPendingBytes - off;
                memcpy(gPending + off, line, first);
                memcpy(gPending, line + first, len + 1 - first);
                gWritten += len + 1;
                if (!gWakeSent && gWritten - gRead >= kWakeBytes) {
                    gWakeSent = true;
                    LightEvent_Signal(&gWake);
                }
            } else {
                gDropped++;
            }
        } else if (gFile) {
            sync = true;
        }
        gHead = (gHead + kRingLines - 1) % kRingLines;
        snprintf(gRing[gHead], kLineLength, "%.*s", n, line + pre);
        LightLock_Unlock(&gLock);
        if (sync) {
            LightLock_Lock(&gIoLock);
            if (gFile) fwrite(line, 1, len + 1, gFile);
            LightLock_Unlock(&gIoLock);
        }
    }
    if (main) {
        const u32 us = u32((svcGetSystemTick() - t0) / (SYSCLOCK_ARM11 / 1000000));
        LightLock_Lock(&gLock);
        gStats.mainUs += us;
        if (us > gStats.mainMaxUs) gStats.mainMaxUs = us;
        gStats.mainLines++;
        LightLock_Unlock(&gLock);
    }
}

Stats takeStats() {
    Stats s;
    if (!gLockReady) return s;
    LightLock_Lock(&gLock);
    s = gStats;
    s.queued = gWritten - gRead;
    gStats = Stats();
    LightLock_Unlock(&gLock);
    return s;
}

const char* recent(int i) {
    if (i < 0 || i >= kRingLines) return "";
    return gRing[(gHead + i) % kRingLines];
}

} // namespace tt::log
