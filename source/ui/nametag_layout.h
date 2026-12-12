#pragma once

namespace tt::ui {

struct NameRect {
    float x, y, w, h, rightX;
};

// Choose one row for both eyes. Test each eye separately after clamping:
// disparity can close a gap in one eye, or move both tags together.
inline float nameTop(NameRect box, const NameRect* nearer, int count, bool stereo = false) {
    const float anchor = box.y;
    for (int i = 0; i < count; ++i) {
        const NameRect& r = nearer[i];
        if (box.y >= r.y + r.h + 1 || r.y >= box.y + box.h + 1) continue;
        if ((box.x >= r.x + r.w + 2 || r.x >= box.x + box.w + 2) &&
            (!stereo || box.rightX >= r.rightX + r.w + 2 || r.rightX >= box.rightX + box.w + 2)) continue;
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
