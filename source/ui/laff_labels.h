#pragma once

#include "ui/laff_meter_atlas.h"

namespace tt::ui {

struct LaffLabels {
    float scale, hpX, maxX;
};

// Widths are unscaled glyph advances. Keep both numbers at the same scale
// throughout a pulse. Their outlines extend 1.5 px right and 1 px left.
inline LaffLabels laffLabels(float size, float hpWidth, float maxWidth) {
    const float wider = hpWidth > maxWidth ? hpWidth : maxWidth;
    float scale = 0.7f * size / 72.0f;
    if (scale < 0.34f) scale = 0.34f;
    if (wider * scale > size * 0.215f) scale = size * 0.215f / wider;
    float hpX = (kLaffHpLabel[0] - 0.012f) * size - hpWidth * scale * 0.5f;
    float maxX = (kLaffMaxLabel[0] + 0.012f) * size - maxWidth * scale * 0.5f;
    const float gap = maxX - (hpX + hpWidth * scale);
    if (hpWidth > 0 && maxWidth > 0 && gap < 4.0f) {
        const float spread = (4.0f - gap) * 0.5f;
        hpX -= spread;
        maxX += spread;
    }
    return {scale, hpX, maxX};
}

} // namespace tt::ui
