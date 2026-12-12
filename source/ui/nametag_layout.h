#pragma once

namespace tt::ui {

struct NameRect {
    float x, y, w, h;
};

// Work in center-eye pixels. Both eyes must choose the same row even when
// horizontal disparity would put just one eye over an overlap threshold.
inline float nameTop(NameRect box, const NameRect* nearer, int count) {
    const float anchor = box.y;
    for (int i = 0; i < count; ++i) {
        const NameRect& r = nearer[i];
        if (box.x >= r.x + r.w + 2 || r.x >= box.x + box.w + 2 ||
            box.y >= r.y + r.h + 1 || r.y >= box.y + box.h + 1) continue;
        const float above = r.y - box.h - 1;
        // Fractional glyph heights can round the same edge into a hit.
        if (!(above < box.y)) continue;
        // Keep the label associated with its owner even in a dense crowd.
        if (above < 2 || anchor - above > 32) return anchor;
        box.y = above;
        // Depth order is independent of screen Y. Check the new row too.
        i = -1;
    }
    return box.y;
}
} // namespace tt::ui
