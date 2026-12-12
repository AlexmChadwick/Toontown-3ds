#include "ui/map_controls.h"
#include "ui/theme.h"
#include "core/memory.h"

#include <cstring>

namespace tt::ui::theme {

namespace {
C3D_Tex controlsTex{};
bool controlsReady = false;

void drawControl(controls::Face index, float x, float y, float w, float h, bool stretch) {
    const auto& s = controls::kFaces[index];
    auto part = [&](int u, int width, float left, float span) {
        const Tex3DS_SubTexture sub = {u16(width), u16(s.h), float(s.x + u) / controls::kWidth,
            1 - float(s.y) / controls::kHeight, float(s.x + u + width) / controls::kWidth,
            1 - float(s.y + s.h) / controls::kHeight};
        C2D_DrawImageAt({&controlsTex, &sub}, left, y, 0.5f, nullptr, span / width, h / s.h);
    };
    if (stretch) {
        const int cap = s.radius + 1;
        part(0, cap, x, cap);
        part(cap, s.w - 2 * cap, x + cap, w - 2 * cap);
        part(s.w - cap, cap, x + w - cap, cap);
    } else {
        part(0, s.w, x, w);
    }
}
} // namespace

void initControls() {
    if (controlsReady) return;
    {
        mem::LinearGuard guard;
        controlsReady = C3D_TexInit(&controlsTex, controls::kWidth, controls::kHeight, GPU_RGBA8);
    }
    if (!controlsReady) return;
    std::memset(controlsTex.data, 0, controlsTex.size);
    controls::paint(static_cast<uint32_t*>(controlsTex.data));
    C3D_TexFlush(&controlsTex);
    C3D_TexSetFilter(&controlsTex, GPU_LINEAR, GPU_LINEAR);
    C3D_TexSetWrap(&controlsTex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
}

void freeControls() {
    if (!controlsReady) return;
    mem::LinearGuard guard;
    C3D_TexDelete(&controlsTex);
    controlsReady = false;
}

void destination(float x, float y, float w, float h, Pill style) {
    if (!controlsReady || w < 32 || style == Pill::Red) return pill(x, y, w, h, style);
    const bool home = w > 48;
    const auto face = home ? (style == Pill::Yellow ? controls::Go : controls::Locked)
                           : (style == Pill::Cyan ? controls::Here : controls::Away);
    drawControl(face, x, y, w, h, home);
}

void binderTab(float x, float y, float w, float h, bool selected) {
    if (controlsReady) return drawControl(selected ? controls::Active : controls::Inactive, x, y, w, h, false);
    button(x, y, w, h, selected ? kYellow : kBinder, selected ? kYellowDark : shade(kBinder, 0.6f), false, 5);
}

} // namespace tt::ui::theme
