#include <cassert>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <unistd.h>
#include "core/autotest.h"
int main() {
    std::filesystem::create_directories("sdmc-out/perf/autotest-fixture/sdmc:/3ds/toontown3ds");
    assert(chdir("sdmc-out/perf/autotest-fixture") == 0);
    const char* path = "sdmc:/3ds/toontown3ds/autotest";
    auto config = [&](bool capture) {
        FILE* file = std::fopen(path, "w");
        assert(file);
        if (!capture) std::fputs("shots off\n", file);
        std::fputs("only run forward,battle: cog attacks,pad: battle sos,view: ttc_\n", file);
        std::fclose(file);
    };
    tt::autotest::Runner enabled, disabled;
    config(false);
    assert(disabled.begin());
    assert(enabled.begin());
    config(true); // A second begin without "shots off" must restore capture.
    assert(enabled.begin());
    int views = 0, attacks = 0, runs = 0, touches = 0;
    for (int frame = 0; frame < 100 * 30 && enabled.active(); ++frame) {
        circlePosition a{}, b{};
        touchPosition ta{}, tb{};
        u32 ha = 0, hb = 0, da = 0, db = 0;
        int sa = 0, sb = 0;
        const bool running = enabled.apply(1.0f / 30, a, ha, da, ta, sa);
        assert(disabled.apply(1.0f / 30, b, hb, db, tb, sb) == running);
        assert(a.dx == b.dx && a.dy == b.dy && ha == hb && da == db && ta.px == tb.px && ta.py == tb.py &&
               sa == sb);
        assert(enabled.active() == disabled.active() && enabled.stepTime() == disabled.stepTime());
        assert(!std::strcmp(enabled.label(), disabled.label()));
        if (da & KEY_TOUCH) ++touches;
        if (const char* shot = enabled.pendingShot()) {
            views += !std::strncmp(shot, "view_ttc_", 9);
            attacks += !std::strncmp(shot, "cog_attacks_", 12);
            runs += !std::strcmp(shot, "run");
        }
        assert(!disabled.pendingShot());
    }
    assert(!enabled.active() && !disabled.active());
    assert(views == 4 && attacks > 1 && runs == 1 && touches == 1);
    std::printf("Capture parity: %d TTC views, %d attack shots, %d run, %d battle touch\n",
                views, attacks, runs, touches);

    // "repeat 2": the selection runs three times, then the script finishes.
    FILE* file = std::fopen(path, "w");
    assert(file);
    std::fputs("shots off\nrepeat 2\nonly travel: map,travel: Loopy Lane\n", file);
    std::fclose(file);
    tt::autotest::Runner soak;
    assert(soak.begin());
    int maps = 0, loopy = 0, other = 0;
    for (int frame = 0; frame < 200 * 30 && soak.active(); ++frame) {
        circlePosition pad{};
        touchPosition touch{};
        u32 held = 0, down = 0;
        int stress = 0;
        soak.apply(1.0f / 30, pad, held, down, touch, stress);
        if (!soak.stepBegan()) continue;
        if (!std::strcmp(soak.label(), "travel: map")) ++maps;
        else if (!std::strcmp(soak.label(), "travel: Loopy Lane")) ++loopy;
        else ++other;
    }
    assert(!soak.active() && maps == 3 && loopy == 3 && other == 0);
    std::printf("Repeat: 3 passes of 2 steps\n");
}
