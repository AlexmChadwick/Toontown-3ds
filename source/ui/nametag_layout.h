#pragma once

#include <algorithm>

namespace tt::ui {

struct NameRect {
    float x, y, w, h, rightX;
};

// Choose one row for both eyes. Test each eye separately after clamping:
// disparity can close a gap in one eye, or move both tags together.
inline float nameTop(NameRect box, const NameRect* nearer, int count, bool stereo = false, bool* blocked = nullptr) {
    if (blocked) *blocked = false;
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
        if (above < 2 || anchor - above > 32) {
            if (blocked) *blocked = true;
            return anchor;
        }
        box.y = above;
        // Depth order is independent of screen Y. Check the new row too.
        i = -1;
    }
    return box.y;
}

// If the higher row is off screen or too far away, try a small horizontal
// adjustment at the original height. Only move if it clears every label in
// both views. The same delta in each eye preserves the owner's disparity.
inline void placeName(NameRect& box, const NameRect* nearer, int count, bool stereo, float screenW, float pad) {
    bool blocked;
    box.y = nameTop(box, nearer, count, stereo, &blocked);
    if (!blocked) return;

    const float limit = std::min(16.0f, box.w * 0.25f);
    float roomLeft = std::min(limit, box.x - pad);
    float roomRight = std::min(limit, screenW - pad - box.w - box.x);
    if (stereo) {
        roomLeft = std::min(roomLeft, box.rightX - pad);
        roomRight = std::min(roomRight, screenW - pad - box.w - box.rightX);
    }
    float left = 0, right = 0;
    auto check = [&](float x, float other, float w) {
        const float toLeft = x + box.w + 2 - other;
        const float toRight = other + w + 2 - x;
        if (toLeft <= 0) roomRight = std::min(roomRight, -toLeft);
        else if (toRight <= 0) roomLeft = std::min(roomLeft, -toRight);
        else {
            left = std::max(left, toLeft);
            right = std::max(right, toRight);
        }
    };
    for (int i = 0; i < count; ++i) {
        const NameRect& r = nearer[i];
        if (box.y >= r.y + r.h + 1 || r.y >= box.y + box.h + 1) continue;
        check(box.x, r.x, r.w);
        if (stereo) check(box.rightX, r.rightX, r.w);
        if (left > roomLeft && right > roomRight) return;
    }
    const float shift = left <= roomLeft ? -left : right;
    box.x += shift;
    if (stereo) box.rightX += shift;
}
} // namespace tt::ui
