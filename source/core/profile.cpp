#include "core/profile.h"

#if TT_PROFILE

#include <cstddef>
#include <cstdio>

#include "core/log.h"

#ifdef __3DS__
#include <3ds.h>
#else
#include <ctime>
#endif

namespace tt::prof {

namespace {

constexpr uint64_t kTickHz = 268111856; // SYSCLOCK_ARM11

const char* const kNames[kCount] = {
    "input",  "player",   "place",    "net",      "remote",   "actors",    "dplace", "dshadow",
    "dtoons", "dact",     "balln",    "hud",      "ui",       "audio",     "wait",   "fend",
    "feupd",  "fedraw",   "bossupd",  "bossdraw", "cogdoupd", "cogdodraw", "levupd", "rooms",
    "props",  "levgames", "minigame", "racing",   "golf",     "estate",    "loads",  "other",
    "dmini",  "dracing",  "dgolf",    "destate",  "shot"};

uint64_t defaultClock() {
#ifdef __3DS__
    return svcGetSystemTick();
#else
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<uint64_t>((static_cast<double>(ts.tv_sec) * 1e9 + static_cast<double>(ts.tv_nsec)) *
                                 (kTickHz / 1e9));
#endif
}

TickFn gClock = defaultClock;

// snprintf at offset n; returns the new offset, never past the end of the buffer.
int append(char* buf, size_t cap, int n, const char* fmt, const char* a, double b) {
    if (n < 0 || static_cast<size_t>(n) >= cap)
        return n;
    const int w = snprintf(buf + n, cap - static_cast<size_t>(n), fmt, a, b);
    if (w < 0)
        return n;
    return static_cast<size_t>(n + w) >= cap ? static_cast<int>(cap) - 1 : n + w;
}

struct Pacing {
    uint64_t ticks = 0;
    unsigned target = 0;
    uint32_t submitted = 0, starts = 0, late = 0, longest = 0;
};

struct State {
    // A refresh interval starts *after* the previous GPU wait. It
    // includes the previous draw and the current simulation, even when
    // a place transition ran an extra main-loop iteration in between.
    uint64_t interval[kCount] = {};
    uint32_t lateSpan = 0, lateReports = 0;
    bool detailed = false, haveInterval = false;
    bool hitchPending = false;
    float hitchTotal = 0, hitchBusy = 0, hitchLargest = 0, hitchWait = 0;
    Section hitchSection = kOther;
    float hitchSync = 0;
    uint32_t hitchSyncs = 0;
    uintptr_t hitchSyncPc = 0;
    uint64_t syncTicks = 0, syncLongest = 0;
    uint32_t syncCount = 0;
    uintptr_t syncPc = 0;
    uint64_t frameStart = 0;
    uint64_t lastLap = 0;
    bool open = false;
    uint64_t frameAcc[kCount] = {};
    uint64_t sum[kCount] = {};
    uint64_t peak[kCount] = {};
    uint64_t sumTotal = 0;
    uint32_t frames = 0;
    uint64_t windowStart = 0;
    // Last completed one-second window.
    float avg[kCount] = {};
    float max[kCount] = {};
    float totalAvg = 0.0f, busyAvg = 0.0f;
    int framesShown = 0;
    uint32_t windows = 0;
    uint32_t loggedWindows = 0;
    Pacing pacing;
};
State gS;

} // namespace

const char* name(Section s) {
    return s >= 0 && s < kCount ? kNames[s] : "";
}

float ticksToMs(uint64_t ticks) {
    return static_cast<float>(static_cast<double>(ticks) * (1000.0 / kTickHz));
}

void setClockForTest(TickFn fn) {
    gClock = fn ? fn : defaultClock;
}

void init() {
    gS = State();
}

void frameBegin() {
    State& s = gS;
    const uint64_t now = gClock();
    if (s.open) {
        // Uninstrumented tails stay visible; never mislabel an early owner as audio.
        s.frameAcc[kOther] += now - s.lastLap;
        if (s.detailed) s.interval[kOther] += now - s.lastLap;
        // A five-second log cadence must not miss a bad intervening frame.
        constexpr float kHitchMs = 50.0f; // post-card frames should stay under this
        const uint64_t total = now - s.frameStart;
        if (ticksToMs(total) >= kHitchMs) {
            s.hitchPending = true;
            s.hitchTotal = ticksToMs(total);
            s.hitchBusy = ticksToMs(total - s.frameAcc[kWait]);
            s.hitchWait = ticksToMs(s.frameAcc[kWait]);
            s.hitchLargest = 0;
            s.hitchSection = kOther;
            s.hitchSync = ticksToMs(s.syncTicks);
            s.hitchSyncs = s.syncCount;
            s.hitchSyncPc = s.syncPc;
            for (int index = 0; index < kCount; ++index) {
                // A normal FrameBegin can hide a second sync earlier in this frame.
                if (index == kWait) continue;
                const float value = ticksToMs(s.frameAcc[index]);
                if (value > s.hitchLargest) {
                    s.hitchLargest = value;
                    s.hitchSection = Section(index);
                }
            }
        }
        for (int i = 0; i < kCount; i++) {
            const uint64_t t = s.frameAcc[i];
            s.sum[i] += t;
            if (t > s.peak[i])
                s.peak[i] = t;
            s.frameAcc[i] = 0;
        }
        s.sumTotal += now - s.frameStart;
        s.frames++;
    }
    if (s.windowStart == 0)
        s.windowStart = now;
    if (now - s.windowStart >= kTickHz && s.frames > 0) {
        s.lateReports = 0;
        const double inv = 1.0 / s.frames;
        for (int i = 0; i < kCount; i++) {
            s.avg[i] = ticksToMs(static_cast<uint64_t>(static_cast<double>(s.sum[i]) * inv));
            s.max[i] = ticksToMs(s.peak[i]);
            s.sum[i] = s.peak[i] = 0;
        }
        s.totalAvg = ticksToMs(static_cast<uint64_t>(static_cast<double>(s.sumTotal) * inv));
        s.busyAvg = s.totalAvg - s.avg[kWait];
        s.framesShown = static_cast<int>(s.frames);
        s.sumTotal = 0;
        s.frames = 0;
        s.windowStart = now;
        s.windows++;
    }
    s.frameStart = s.lastLap = now;
    s.syncTicks = s.syncLongest = 0;
    s.syncCount = 0;
    s.syncPc = 0;
    s.open = true;
}

void noteSync(uint64_t ticks, uintptr_t caller) {
    State& s = gS;
    s.syncTicks += ticks;
    s.syncCount++;
    if (ticks >= s.syncLongest) {
        s.syncLongest = ticks;
        s.syncPc = caller;
    }
}

void noteLate(uint32_t span) {
    if (gS.detailed) gS.lateSpan = span;
}

static void finishInterval(State& s, uint64_t wait) {
    // Bound the diagnostics in overload. The pacing counters continue
    // to count every miss even when this sample limit is reached.
    if (s.haveInterval && s.lateSpan && s.lateReports < 3) {
        ++s.lateReports;
        int first = 0, second = 1;
        if (s.interval[1] > s.interval[0]) first = 1, second = 0;
        uint64_t busy = s.interval[0] + s.interval[1];
        for (int i = 2; i < kCount; ++i) {
            busy += s.interval[i];
            if (s.interval[i] > s.interval[first]) {
                second = first;
                first = i;
            } else if (s.interval[i] > s.interval[second]) second = i;
        }
        log::write("prof: late %lu vblanks busy %.2f ms wait %.2f largest %s %.2f next %s %.2f",
                   static_cast<unsigned long>(s.lateSpan), double(ticksToMs(busy)), double(ticksToMs(wait)),
                   name(Section(first)), double(ticksToMs(s.interval[first])),
                   name(Section(second)), double(ticksToMs(s.interval[second])));
    }
    for (auto& t : s.interval) t = 0;
    s.lateSpan = 0;
    s.haveInterval = true;
}

void lap(Section sec) {
    State& s = gS;
    const uint64_t now = gClock();
    s.frameAcc[sec] += now - s.lastLap;
    if (s.detailed) {
        if (sec == kWait) finishInterval(s, now - s.lastLap);
        else s.interval[sec] += now - s.lastLap;
    }
    s.lastLap = now;
}

float avgMs(Section s) {
    return s >= 0 && s < kCount ? gS.avg[s] : 0.0f;
}
float maxMs(Section s) {
    return s >= 0 && s < kCount ? gS.max[s] : 0.0f;
}
float totalAvgMs() {
    return gS.totalAvg;
}
float busyAvgMs() {
    return gS.busyAvg;
}
int windowFrames() {
    return gS.framesShown;
}

void notePacing(bool eligible, uint64_t elapsedTicks, unsigned target, uint32_t submitted,
                uint32_t starts, uint32_t late, uint32_t longest) {
    if (!eligible || elapsedTicks < kTickHz || (target != 30 && target != 60)) return;
    Pacing& p = gS.pacing;
    if (p.target != target) p = {};
    p.target = target;
    p.ticks += elapsedTicks;
    p.submitted += submitted;
    p.starts += starts;
    p.late += late;
    if (longest > p.longest) p.longest = longest;
}

void logWindow(const char* label, bool detailed) {
    State& s = gS;
    if (s.detailed != detailed) {
        s.detailed = detailed;
        s.haveInterval = false;
        s.lateSpan = 0;
    }
    if (s.hitchPending) {
        if (s.hitchSyncs)
            log::write("prof: [%s] hitch total %.2f busy %.2f ms largest %s %.2f wait %.2f sync %.2f x%u at %08lx",
                       label, double(s.hitchTotal), double(s.hitchBusy), name(s.hitchSection), double(s.hitchLargest),
                       double(s.hitchWait), double(s.hitchSync), unsigned(s.hitchSyncs),
                       static_cast<unsigned long>(s.hitchSyncPc));
        else
            log::write("prof: [%s] hitch total %.2f busy %.2f ms largest %s %.2f wait %.2f", label, double(s.hitchTotal),
                       double(s.hitchBusy), name(s.hitchSection), double(s.hitchLargest), double(s.hitchWait));
        s.hitchPending = false;
    }
    if (s.windows == 0 || s.windows - s.loggedWindows < static_cast<uint32_t>(kLogPeriodSec))
        return;
    s.loggedWindows = s.windows;
    const Pacing p = s.pacing;
    s.pacing = {};
    if (!detailed) {
        // During ordinary play avoid formatting 74 floats and emitting 14
        // lines on one frame. Keep immediate hitch diagnostics above.
        int peak = kInput;
        for (int i = 1; i < kCount; ++i) {
            if (i != kWait && s.max[i] > s.max[peak]) peak = i;
        }
        // The timing prefix covers the last CPU window. Combine only completed
        // GPU samples and convert their total duration once to preserve fractions.
        if (p.target) {
            log::write("prof: [%s] frames %d total %.2f busy %.2f ms peak %s %.2f"
                       " pace %lu ms target %u submitted %lu starts %lu late %lu longest %lu vblanks",
                       label, s.framesShown, double(s.totalAvg), double(s.busyAvg), kNames[peak], double(s.max[peak]),
                       static_cast<unsigned long>(p.ticks * 1000 / kTickHz), p.target,
                       static_cast<unsigned long>(p.submitted), static_cast<unsigned long>(p.starts),
                       static_cast<unsigned long>(p.late), static_cast<unsigned long>(p.longest));
        } else {
            log::write("prof: [%s] frames %d total %.2f busy %.2f ms peak %s %.2f", label,
                       s.framesShown, double(s.totalAvg), double(s.busyAvg), kNames[peak], double(s.max[peak]));
        }
        return;
    }
    char line[200];
    int n = snprintf(line, sizeof(line), "prof: [%s] frames %d total %.2f busy %.2f ms avg:", label,
                     s.framesShown, static_cast<double>(s.totalAvg), static_cast<double>(s.busyAvg));
    for (int i = 0; i < kCount; i++) {
        if (i && i % 6 == 0) {
            log::write("%s", line);
            n = snprintf(line, sizeof(line), "prof: [%s] avg:", label);
        }
        n = append(line, sizeof(line), n, " %s %.2f", kNames[i], static_cast<double>(s.avg[i]));
    }
    log::write("%s", line);
    n = snprintf(line, sizeof(line), "prof: [%s] max:", label);
    for (int i = 0; i < kCount; i++) {
        if (i && i % 6 == 0) {
            log::write("%s", line);
            n = snprintf(line, sizeof(line), "prof: [%s] max:", label);
        }
        n = append(line, sizeof(line), n, " %s %.1f", kNames[i], static_cast<double>(s.max[i]));
    }
    log::write("%s", line);
}

} // namespace tt::prof

#endif // TT_PROFILE
