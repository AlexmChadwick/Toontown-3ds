#pragma once

#include <algorithm>
#include <cmath>

namespace tt::ui {

// The Map tab leaves 130 px of height, the Book leaves 107. Keep the map at full
// scale in both and spend only the unused width on the key and its paper margin.
struct MapKey {
    float mapX;
    float x = 0, y = 0, w = 0, h = 0;
    float step = 0, scale = 0;
    float iconX = 0, textX = 0, textWidth = 0;

    MapKey(float left, float top, float width, float height, float mapWidth, int rows) {
        const float spare = width - mapWidth;
        mapX = left + spare * 0.5f;
        if (!rows || spare < 70 || height < 14 * rows + 8) return;
        w = std::min(96.0f, spare - 4);
        const float gap = std::min(16.0f, spare - w);
        mapX = left + std::floor((spare - w - gap) * 0.5f);
        x = mapX + mapWidth + gap;
        step = std::min(18.0f, std::floor((height - 8) / rows));
        h = 8 + rows * step;
        y = top + std::floor((height - h) * 0.5f);
        // Narrow maps have room to rule the margin. Wide maps keep the compact key.
        const bool roomy = w >= 84;
        iconX = x + (roomy ? 12 : 8);
        textX = x + (roomy ? 26 : 16);
        textWidth = x + w - textX - (roomy ? 8 : 3);
        scale = roomy ? std::min(0.5f, step / 32.0f) : 0.42f;
    }
};

} // namespace tt::ui
