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
    ticks += 8043356;
    lap(kLoads);
    ticks += 9383915;
    lap(kWait);
    frameBegin();
    logWindow("second wait");
    for (int i = 0; i < 360; ++i) {
        ticks += 804336;
        lap(kBottomUi);
        ticks += 8043356;
        lap(kWait);
        frameBegin();
        logWindow(i < 180 ? "compact" : "verbose", i >= 180);
    }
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
    // Reconstruct work across a successful present, a continue and
    // the next simulation. The first begin and ordinary play stay quiet.
    init();
    frameBegin();
    logWindow("trace", true);
    noteLate(10);
    lap(kWait);
    ticks += 2681119;
    lap(kDrawPlace);
    ticks += 268112;
    frameBegin();
    ticks += 536224;
    lap(kLoads);
    frameBegin();
    ticks += 1340559;
    lap(kPlace);
    ticks += 4021678;
    noteLate(2);
    lap(kWait);
    for (int j = 0; j < 10; ++j) {
        ticks += 536224;
        lap(kNet);
        noteLate(3);
        lap(kWait);
    }
    ticks += 268111856;
    frameBegin();
    logWindow("no trace", false);
    noteLate(7);
    lap(kWait);
    // CPU updates and GPU submissions have independent counts. Report only
    // completed, eligible samples from the latest target, including a stall.
    init();
    frameBegin();
    constexpr uint64_t hz = 268111856;
    auto second = [] {
        for (int i = 0; i < 25; ++i) {
            ticks += 10724475; // 40 ms, no hitch
            frameBegin();
            logWindow("play", false);
        }
    };
    notePacing(true, hz, 30, 30, 30, 1, 6);
    second();
    notePacing(true, hz + hz / 1600, 60, 59, 58, 2, 4);
    second();
    notePacing(false, hz * 8, 60, 77, 77, 77, 99);
    second();
    notePacing(true, hz + hz / 1600, 60, 56, 56, 3, 3);
    second();
    notePacing(true, hz, 60, 0, 0, 0, 0);
    second();
    // The next report must contain no carry-over, even with a partial sample.
    notePacing(true, hz - 1, 60, 33, 33, 2, 7);
    for (int i = 0; i < kLogPeriodSec; ++i) second();
    std::puts("Exclusive profiler, early-owner tail, names and busy/wait accounting PASS");
}
