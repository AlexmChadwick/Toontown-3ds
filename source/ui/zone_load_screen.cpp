#include "ui/zone_load_screen.h"

#include <cstdio>
#include <cmath>
#include <new>

#include "core/log.h"
#include "game/loading_tips.h"
#include "render/model.h"
#include "render/renderer.h"
#include "quest/quest_text.h"
#include "render/ui_font.h"
#include "ui/loading_atlas.h"
#include "ui/theme.h"
#include "world/place.h"

namespace tt::ui {

class ZoneLoadScreen::Models {
public:
    render::Model bg;
    render::Model gui;
    render::Model logo;
    C2D_TextBuf text = nullptr;
    // A card has one tip and one destination across both eyes and
    // the touch screen. Keep those two runs instead of a general cache.
    C2D_Text tip{}, label{};
    u32 destination = 0;
    float labelScale = 0.0f;
    float progress = 0.0f;
};

namespace {
constexpr float kPi = 3.14159265f;

const char* caption(u32 zoneId, char (&name)[64]) {
    const auto kind = tt::world::placeKind(zoneId);
    // Interior titles can fall back to the surrounding street. Keep
    // the building caption in that case, even on an older data set.
    if (kind != tt::world::PlaceKind::Interior) {
        const char* title = quest::placeTitle(static_cast<int32_t>(zoneId));
        if (title && *title) {
            const int n = std::snprintf(name, sizeof(name), "Loading %s...", title);
            if (n > 0 && n < int(sizeof(name))) return name;
        }
    }
    switch (kind) {
    case tt::world::PlaceKind::Street: return "Loading the street...";
    case tt::world::PlaceKind::Interior: return "Loading the building...";
    case tt::world::PlaceKind::Playground: return "Loading the playground...";
    }
    return "Loading...";
}
} // namespace

void ZoneLoadScreen::ensure() {
    if (tried_) return;
    tried_ = true;
    models_ = new (std::nothrow) Models;
    if (!models_) return;
    models_->text = C2D_TextBufNew(256);
    if (!models_->bg.load("romfs:/baked/loading_bg.ttm")) TT_LOG("loadscreen: no loading_bg.ttm");
    if (!models_->logo.load("romfs:/baked/title_logo.ttm")) TT_LOG("loadscreen: no title_logo.ttm");
    if (!models_->gui.load("romfs:/baked/loading_gui.ttm")) TT_LOG("loadscreen: no loading_gui.ttm");
    tip_ = static_cast<u32>(osGetTime() / 4000u) % static_cast<u32>(tt::game::kLoadingTipCount);
}

void ZoneLoadScreen::release() {
    tried_ = false; // allow recovery on the next trip after a failed allocation
    if (!models_) return;
    if (models_->text) C2D_TextBufDelete(models_->text);
    delete models_;
    models_ = nullptr;
}

void ZoneLoadScreen::drawCard(render::Renderer& renderer, const C3D_FVec& eye, const C3D_FVec& at) {
    ensure();
    if (!models_ || !models_->bg.loaded()) return;
    constexpr float kDist = 40.0f;
    const float fx = at.x - eye.x, fy = at.y - eye.y, fz = at.z - eye.z;
    const float len = sqrtf(fx * fx + fy * fy + fz * fz);
    if (len <= 0.0f) return;
    const float halfH = tanf(render::Renderer::kFovYDeg * 0.5f * kPi / 180.0f) * kDist * 1.08f;
    const float halfW = halfH * (400.0f / 240.0f);
    C3D_Mtx m;
    Mtx_Identity(&m);
    Mtx_Translate(&m, eye.x + fx / len * kDist, eye.y + fy / len * kDist, eye.z + fz / len * kDist, true);
    Mtx_RotateZ(&m, atan2f(-fx, fy), true);
    Mtx_RotateX(&m, atan2f(fz, sqrtf(fx * fx + fy * fy)), true);
    Mtx_Scale(&m, halfW / 1.33333f, 1.0f, halfH);
    renderer.drawModel(models_->bg, m);
}

void ZoneLoadScreen::drawUi(render::Renderer& renderer, C3D_RenderTarget* bottom, bool stereo, u32 zoneId,
                            float progress) {
    ensure();
    if (models_ && models_->text && (models_->destination != zoneId || !models_->labelScale)) {
        char tip[192], name[64];
        std::snprintf(tip, sizeof(tip), "%s\n%s", game::kTipTitle, game::kLoadingTips[tip_]);
        C2D_TextBufClear(models_->text);
        render::textParse(&models_->tip, models_->text, tip);
        C2D_TextOptimize(&models_->tip);
        render::textParse(&models_->label, models_->text, caption(zoneId, name));
        C2D_TextOptimize(&models_->label);
        float width = 0;
        C2D_TextGetDimensions(&models_->label, 1, 1, &width, nullptr);
        models_->labelScale = width > 0 ? fminf(0.62f, 280.0f / width) : 0.62f;
        models_->destination = zoneId;
        models_->progress = 0.0f;
    }
    progress = fminf(1.0f, fmaxf(0.0f, progress));
    if (models_) {
        models_->progress = fmaxf(progress, models_->progress);
        progress = models_->progress;
    }
    const LoadingArtRect& scroll = kLoadingArtRects[int(LoadingArt::Scroll)];
    auto overlay = [&](C3D_RenderTarget* target, float screenW) {
        if (!target) return;
        C2D_SceneBegin(target);
        const bool top = screenW > 360.0f;
        // Always show progress, even if the card art or text couldn't be allocated.
        const float barX = 24.0f, barW = screenW - 48.0f, barY = top ? 227.0f : 217.0f;
        C2D_DrawRectSolid(barX - 2, barY - 2, 0.5f, barW + 4, 12, theme::kBlueDark);
        C2D_DrawRectSolid(barX, barY, 0.6f, barW, 8, theme::kBinder);
        C2D_DrawRectSolid(barX, barY, 0.7f, barW * progress, 8, theme::kYellow);
        if (!models_ || !models_->text) return;
        const float sc = top ? 1.0f : 1.36f;
        const float x = (screenW - scroll.w * sc) * 0.5f;
        const float y = top ? 79.0f : 12.0f;
        if (C3D_Tex* tex = models_->gui.loaded() ? models_->gui.texture(0) : nullptr) {
            const float u0 = scroll.x / kLoadingAtlasW, u1 = (scroll.x + scroll.w) / kLoadingAtlasW;
            const float v0 = 1.0f - scroll.y / kLoadingAtlasH;
            const float v1 = 1.0f - (scroll.y + scroll.h) / kLoadingAtlasH;
            Tex3DS_SubTexture sub{uint16_t(scroll.w + 0.5f), uint16_t(scroll.h + 0.5f), u0, v0, u1, v1};
            C2D_DrawImageAt(C2D_Image{tex, &sub}, x, y, 0.5f, nullptr, sc, sc);
        } else {
            theme::paper(x, y, scroll.w * sc, scroll.h * sc, 6.0f);
        }
        const u32 brown = C2D_Color32(0x66, 0x4D, 0x33, 0xFF);
        C2D_DrawText(&models_->tip, C2D_WithColor | C2D_WordWrap, x + 18 * sc, y + 20 * sc, 0.5f,
                     0.42f * sc, 0.42f * sc, brown, (scroll.w - 36) * sc);
        if (top && models_->logo.loaded() && models_->logo.texture(0)) {
            Tex3DS_SubTexture sub{256, 128, 0.0f, 1.0f, 1.0f, 0.0f};
            const float lw = 205.0f, lh = 72.0f;
            C2D_DrawImageAt(C2D_Image{models_->logo.texture(0), &sub}, (screenW - lw) * 0.5f, 6.0f, 0.5f, nullptr,
                            lw / 256.0f, lh / 128.0f);
        }
        const float scale = models_->labelScale;
        const float baseline = top ? 204.0f : 188.0f;
        constexpr u32 flags = C2D_WithColor | C2D_AlignCenter;
        C2D_DrawText(&models_->label, flags, screenW * 0.5f + 1, baseline + 1, 0.5f, scale, scale,
                     C2D_Color32(0, 0, 0x60, 0xFF));
        C2D_DrawText(&models_->label, flags, screenW * 0.5f, baseline, 0.5f, scale, scale, theme::kWhite);
    };
    overlay(renderer.topLeft(), 400.0f);
    if (stereo) overlay(renderer.topRight(), 400.0f);
    if (bottom) {
        C2D_TargetClear(bottom, theme::kSkyTop);
        C2D_SceneBegin(bottom);
        // The progress card's texture, stretched to the touch screen, plus the same caption.
        if (C3D_Tex* bg = models_ && models_->bg.loaded() ? models_->bg.texture(0) : nullptr) {
            Tex3DS_SubTexture sub{bg->width, bg->height, 0.0f, 1.0f, 1.0f, 0.0f};
            C2D_DrawImageAt(C2D_Image{bg, &sub}, 0.0f, 0.0f, 0.0f, nullptr, 320.0f / bg->width, 240.0f / bg->height);
        } else {
            C2D_DrawRectSolid(0, 0, 0.0f, 320, 240, theme::kSkyTop);
        }
        overlay(bottom, 320.0f);
    }
}

} // namespace tt::ui
