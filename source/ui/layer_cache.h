// A static band of the bottom screen drawn once into a VRAM texture and shown as one image
// until its look changes. citro2d has no retained mode: a row of gradient pills is hundreds
// of strips every frame (the Map tab's teleport row was 0.88 of the bottom screen's 1.5 ms
// in Old 3DS Azahar).
#pragma once

#include <3ds.h>
#include <citro2d.h>

namespace tt::ui {

// The bottom screen target a cache returns to after redrawing (Ui::draw sets it every frame).
// Unset, every cache draws directly.
void setLayerScreen(C3D_RenderTarget* screen);

class LayerCache {
public:
    // Screen rows y0 .. y1 (at most 256) across the full 320 px width, in a 512 x 64, 128 or
    // 256 RGBA8 VRAM texture (128, 256 or 512 KB).
    LayerCache(float y0, float y1) : y0_(y0), y1_(y1) {}
    // Calls draw(arg) into the texture when `changed` or nothing is cached yet, then shows the
    // texture at z. Everything the band draws must be opaque or clear and sit at z (alpha
    // blending keeps alpha 1 under text, so the image composites as the direct draw did).
    // Without VRAM for the texture, or before setLayerScreen, draw(arg) runs every frame.
    void draw(bool changed, void (*draw)(const void* arg), const void* arg, float z = 0.5f);
    // True while draw(arg) runs into a cache texture (not on the direct fallback): a band over
    // a background can draw that background then, so the texture comes out opaque.
    static bool capturing();

private:
    bool ready();
    float y0_, y1_;
    C3D_Tex tex_{};
    C3D_RenderTarget* target_ = nullptr;
    Tex3DS_SubTexture sub_{};
    C2D_Image image_{};
    bool tried_ = false, valid_ = false;
};

} // namespace tt::ui
