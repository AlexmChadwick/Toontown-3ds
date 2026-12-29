#pragma once

#include <citro2d.h>

namespace tt::ui {

// Citro2D queues geometry. Submit the last batch while depth writes
// are still disabled, before changing target or returning to the UI.
template<class Draw>
void drawTopOverlay(C3D_RenderTarget* left, C3D_RenderTarget* right, Draw draw) {
    const int eyes = right ? 2 : 1;
    for (int eye = 0; eye < eyes; ++eye) {
        C2D_SceneBegin(eye ? right : left);
        C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
        draw(eye);
        C2D_Flush();
    }
    C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_ALL);
}

} // namespace tt::ui
