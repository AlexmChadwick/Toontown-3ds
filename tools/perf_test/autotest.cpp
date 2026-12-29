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
        std::fputs("only run forward,run + turn right,walk (B),camera orbit (L),battle: cog attacks,pad: battle sos,view: ttc_,streetturn:\n", file);
        if (!capture) std::fputs("shots off\r\n", file);
        std::fclose(file);
    };
    tt::autotest::Runner enabled, disabled;
    assert(!enabled.captureEnabled());
    config(false);
    assert(!tt::autotest::bootCaptureEnabled());
    assert(disabled.begin());
    assert(enabled.begin());
    assert(!enabled.captureEnabled() && !disabled.captureEnabled());
    config(true); // A second begin without "shots off" must restore capture.
    assert(tt::autotest::bootCaptureEnabled());
    assert(enabled.begin());
    assert(enabled.captureEnabled());
    int views = 0, attacks = 0, runs = 0, touches = 0, traces = 0, streetShots = 0;
    unsigned motion = 0;
    for (int frame = 0; frame < 110 * 30 && enabled.active(); ++frame) {
        circlePosition a{}, b{};
        touchPosition ta{}, tb{};
        u32 ha = 0, hb = 0, da = 0, db = 0;
        int sa = 0, sb = 0;
        const bool running = enabled.apply(1.0f / 30, a, ha, da, ta, sa);
        assert(disabled.apply(1.0f / 30, b, hb, db, tb, sb) == running);
        assert(a.dx == b.dx && a.dy == b.dy && ha == hb && da == db && ta.px == tb.px && ta.py == tb.py &&
               sa == sb);
        assert(enabled.active() == disabled.active() && enabled.stepTime() == disabled.stepTime());
        assert(enabled.captureEnabled() == enabled.active() && !disabled.captureEnabled());
        assert(!std::strcmp(enabled.label(), disabled.label()));
        assert(!disabled.traceOrbit());
        // Check applied input, including the frame that advances the label.
        // Only the TTC and street motion steps move vertically or orbit here.
        assert(enabled.traceOrbit() == (a.dy != 0 || (ha & (KEY_L | KEY_R)) != 0));
        if (enabled.traceOrbit())
            motion |= (ha & KEY_R) ? 16u : a.dy < 0 ? 32u : (ha & KEY_L) ? 1u : (ha & KEY_B) ? 2u : a.dx ? 4u : 8u;
        traces += enabled.traceOrbit();
        if (da & KEY_TOUCH) ++touches;
        if (const char* shot = enabled.pendingShot()) {
            views += !std::strncmp(shot, "view_ttc_", 9);
            attacks += !std::strncmp(shot, "cog_attacks_", 12);
            runs += !std::strcmp(shot, "run");
            streetShots += !std::strncmp(shot, "streetturn_", 11);
        }
        assert(!disabled.pendingShot());
    }
    assert(!enabled.active() && !disabled.active());
    assert(motion == 63 && streetShots == 2 && traces > 1 && !enabled.traceOrbit());
    assert(views == 4 && attacks > 1 && runs == 1 && touches == 1);
    // An ordinary Book capture must never accidentally change a persistent setting.
    auto rateScript = [&](const char* only, int fps, int expectedPresses) {
        FILE* file = std::fopen(path, "w");
        assert(file);
        std::fprintf(file, "only %s\n", only);
        std::fclose(file);
        tt::autotest::Runner runner;
        assert(runner.begin());
        const u32 check[] = {KEY_DDOWN, KEY_DRIGHT, KEY_A, KEY_TOUCH, KEY_B};
        int presses = 0, stylusFrames = 0;
        for (int frame = 0; frame < 10 * fps && runner.active(); ++frame) {
            circlePosition pad{};
            touchPosition touch{};
            u32 held = 0, down = 0;
            int stress = 0;
            runner.apply(1.0f / fps, pad, held, down, touch, stress);
            if (held & KEY_TOUCH) {
                assert(touch.px == 237 && touch.py == 40);
                ++stylusFrames;
            }
            if (down) {
                assert(presses < expectedPresses);
                assert(down == check[5 - expectedPresses + presses]);
                ++presses;
            }
        }
        assert(!runner.active() && presses == expectedPresses);
        assert(stylusFrames == (expectedPresses ? 6 : 0));
    };
    rateScript("book: options", 30, 0);
    rateScript("ratecheck", 30, 5);
    rateScript("ratetoggle", 60, 2);
    FILE* hq = std::fopen(path, "w");
    assert(hq);
    std::fputs("only ttc_hq:\n", hq);
    std::fclose(hq);
    assert(enabled.begin());
    int approaches = 0, walks = 0, photos = 0;
    bool moving = false;
    for (int frame = 0; frame < 42 * 60 && enabled.active(); ++frame) {
        circlePosition pad{};
        touchPosition touch{};
        u32 held = 0, down = 0;
        int stress = 0;
        enabled.apply(1.0f / 60, pad, held, down, touch, stress);
        if (enabled.stepBegan() && !std::strncmp(enabled.label(), "ttc_hq: approach ", 17)) ++approaches;
        if (pad.dy && !moving) ++walks;
        moving = pad.dy != 0;
        assert(!down && !held);
        if (enabled.pendingShot()) ++photos;
    }
    assert(!enabled.active() && approaches == 4 && walks == 4 && photos == 6);
    for (int fps : {10, 30, 60}) {
        FILE* script = std::fopen(path, "w");
        assert(script);
        std::fputs("only rendercheck:\n", script);
        std::fclose(script);
        tt::autotest::Runner runner;
        assert(runner.begin());
        const u32 inputs[] = {KEY_Y, KEY_TOUCH, KEY_SELECT};
        const char* labels[] = {"render_map", "render_toon", "render_debug"};
        int shots = 0, frames = 0;
        for (int frame = 0; frame < fps * 2 && runner.active(); ++frame) {
            circlePosition pad{};
            touchPosition touch{};
            u32 held = 0, down = 0;
            int stress = 0;
            if (!runner.apply(1.0f / fps, pad, held, down, touch, stress)) break;
            assert(shots < 3 && down == (frames ? 0u : inputs[shots]));
            ++frames;
            if (runner.pendingShot()) {
                assert(frames >= 2 && !std::strcmp(labels[shots], runner.pendingShot()));
                ++shots;
                frames = 0;
            }
        }
        assert(shots == 3 && !runner.active());
    }
    assert(std::remove(path) == 0);
    assert(!tt::autotest::bootCaptureEnabled());
    std::printf("Capture parity: %d TTC views, %d attack shots, %d run, %d battle touch\n",
                views, attacks, runs, touches);
}
