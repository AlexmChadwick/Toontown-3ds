// Record Citro2D's deferred batch and target at each depth-state change.
#include <cassert>
#include <cstdio>

struct C3D_RenderTarget {
    int batches = 0;
};
enum { GPU_ALWAYS, GPU_WRITE_COLOR, GPU_GEQUAL, GPU_WRITE_ALL };
static C3D_RenderTarget* target;
static bool queued, depth = true;

static void C2D_SceneBegin(C3D_RenderTarget* next) {
    assert(!queued && next);
    target = next;
}
static void C3D_DepthTest(bool enabled, int test, int write) {
    assert(!queued);
    assert(test == (enabled ? GPU_GEQUAL : GPU_ALWAYS));
    assert(write == (enabled ? GPU_WRITE_ALL : GPU_WRITE_COLOR));
    depth = enabled;
}
static void C2D_Flush() {
    assert(!depth && queued);
    ++target->batches;
    queued = false;
}

#include "ui/top_overlay.h"

int main() {
    C3D_RenderTarget left, right;
    int calls = 0;
    auto submit = [&](int eye) {
        assert(!depth && !queued);
        assert(eye == calls++ && target == (eye ? &right : &left));
        queued = true;
    };
    tt::ui::drawTopOverlay(&left, nullptr, submit);
    assert(depth && calls == 1 && left.batches == 1 && right.batches == 0);
    calls = 0;
    tt::ui::drawTopOverlay(&left, &right, submit);
    assert(depth && calls == 2 && left.batches == 2 && right.batches == 1);
    puts("Overlay target order, deferred flush and depth restore passed in mono and stereo");
}
