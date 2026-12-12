#include "core/watchdog.h"

#include <3ds.h>

#include "core/gpu_sync.h"
#include "core/log.h"
#include "core/profile.h"

namespace tt::watchdog {
namespace {

constexpr uint64_t kStuckMs = 3000;
constexpr uint64_t kRepeatMs = 10000;

volatile uint32_t gBeat = 0;
volatile bool gRun = false;
Thread gThread = nullptr;

uint64_t nowMs() { return osGetTime(); }

void watchMain(void*) {
    uint32_t last = gBeat;
    uint64_t lastChange = nowMs();
    uint64_t nextReport = kStuckMs;
    bool reported = false;
    while (gRun) {
        svcSleepThread(500LL * 1000 * 1000);
        const uint64_t now = nowMs();
        const uint32_t beat = gBeat;
        if (!gpu::vblankLive()) { // suspended or exiting: no frames expected
            last = beat;
            lastChange = now;
            reported = false;
            continue;
        }
        if (beat != last) {
            if (reported) {
                TT_LOG("watchdog: main thread resumed after %lu ms", (unsigned long)(now - lastChange));
                log::flush();
            }
            last = beat;
            lastChange = now;
            reported = false;
            nextReport = kStuckMs;
            continue;
        }
        const uint64_t stuck = now - lastChange;
        if (stuck >= nextReport) {
            TT_LOG("watchdog: no frame for %lu ms (frame %lu), after section %s, gpu wait %s",
                   (unsigned long)stuck, (unsigned long)beat, prof::name(prof::lastLapped()),
                   gpu::waitName());
            log::flush();
            reported = true;
            nextReport = stuck + kRepeatMs;
        }
    }
}

} // namespace

void beat() { gBeat = gBeat + 1; }

void start() {
    if (gThread) return;
    gRun = true;
    gThread = threadCreate(watchMain, nullptr, 8 * 1024, 0x28, 0, false);
    if (!gThread) {
        gRun = false;
        TT_LOG("watchdog: thread not started");
    }
}

void stop() {
    if (!gThread) return;
    gRun = false;
    gpu::joinBounded(gThread, "watchdog", 1000ULL * 1000 * 1000);
    gThread = nullptr;
}

} // namespace tt::watchdog
