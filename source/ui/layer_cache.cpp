#include "ui/layer_cache.h"

namespace tt::ui {

namespace {
C3D_RenderTarget* gScreen = nullptr;
constexpr int kTexW = 512, kTexH = 64, kScreenW = 320;
} // namespace

void setLayerScreen(C3D_RenderTarget* screen) { gScreen = screen; }

bool LayerCache::ready() {
    if (tried_) return target_ != nullptr;
    tried_ = true;
    if (y1_ - y0_ > kTexH || y1_ <= y0_) return false;
    if (!C3D_TexInitVRAM(&tex_, kTexW, kTexH, GPU_RGBA8)) return false;
    target_ = C3D_RenderTargetCreateFromTex(&tex_, GPU_TEXFACE_2D, 0, C3D_DEPTHTYPE(-1));
    if (!target_) {
        C3D_TexDelete(&tex_);
        return false;
    }
    C3D_TexSetFilter(&tex_, GPU_NEAREST, GPU_NEAREST);
    sub_.width = kScreenW;
    sub_.height = static_cast<u16>(y1_ - y0_);
    sub_.left = 0.0f;
    sub_.top = 1.0f;
    sub_.right = float(kScreenW) / kTexW;
    sub_.bottom = 1.0f - (y1_ - y0_) / kTexH;
    image_.tex = &tex_;
    image_.subtex = &sub_;
    return true;
}

void LayerCache::draw(bool changed, void (*fn)(const void*), const void* arg, float z) {
    if (!gScreen || !ready()) {
        fn(arg);
        return;
    }
    if (changed || !valid_) {
        C2D_SceneBegin(target_); // flushes what the screen has so far
        C2D_TargetClear(target_, 0);
        // Straight alpha "over": text on an opaque pill keeps alpha 1 in the texture.
        C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_ONE,
                       GPU_ONE_MINUS_SRC_ALPHA);
        C2D_ViewTranslate(0.0f, -y0_);
        fn(arg);
        C2D_Flush();
        C2D_ViewReset();
        C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_SRC_ALPHA,
                       GPU_ONE_MINUS_SRC_ALPHA);
        C2D_SceneBegin(gScreen);
        valid_ = true;
    }
    C2D_DrawImageAt(image_, 0.0f, y0_, z);
}

} // namespace tt::ui
