#include "core/profile.h"
#include <cassert>
#include <cmath>
#include <cstdio>
static uint64_t ticks = 1;
static uint64_t clockTick() {
    return ticks;
}
int main() {
    using namespace tt::prof;
    init();
    setClockForTest(clockTick);
    frameBegin();
    for (int frame = 0; frame < 31; ++frame) {
        ticks += 268112;
        lap(kFrontUpdate);
        ticks += 804336;
        lap(kBossDraw);
        ticks += 8043356;
        lap(kWait);
        ticks += 268112;
        frameBegin();
    }
    assert(avgMs(kAudio) == 0);
    assert(std::fabs(avgMs(kFrontUpdate) - 1) < .01f);
    assert(std::fabs(avgMs(kBossDraw) - 3) < .01f);
    assert(std::fabs(avgMs(kOther) - 1) < .01f);
    assert(std::fabs(busyAvgMs() - 5) < .01f);
    for (int i = 0; i < kCount; ++i)
        assert(name(Section(i))[0]);
    ticks += 33513982;
    lap(kLoads);
    frameBegin();
    logWindow("test hitch");
    // A sync inside a section is named on the hitch line, then cleared.
    ticks += 2681119;
    lap(kPlace);
    noteSync(7507313, 0x123456);
    ticks += 7507313;
    lap(kPlace);
    ticks += 8043356;
    lap(kWait);
    ticks += 2681119;
    lap(kDrawPlace);
    frameBegin();
    logWindow("sync hitch");
    ticks += 268112;
    frameBegin();
    logWindow("after sync");
    // Main-thread file opens: total, count and the slowest path's last 39 characters.
    ticks += 268112;
    noteFile(2681119, "sdmc:/3ds/toontown3ds/data/zones/2200.tmap");
    noteFile(13405595, "sdmc:/3ds/toontown3ds/data/audio/music/tt_street.tsnd");
    ticks += 16086714;
    lap(kPlace);
    frameBegin();
    logWindow("file hitch");
    // A long vblank wait does not hide the busy section that caused the overrun.
    ticks += 4021678;
    lap(kDrawActors);
    ticks += 10724475;
    lap(kWait);
    ticks += 1340559;
    lap(kDrawPlace);
    frameBegin();
    logWindow("wait hitch");
    std::puts("Exclusive profiler, early-owner tail, names and busy/wait accounting PASS");
}
