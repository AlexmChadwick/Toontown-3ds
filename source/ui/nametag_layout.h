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

// Only move horizontally if it clears every plate on this row in both views.
// The same delta in each eye preserves the owner's disparity.
inline bool nudgeName(NameRect& box, const NameRect* nearer, int count, bool stereo, float screenW, float pad) {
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
        // Use the same subtraction as the raised row. Adding a fractional height
        // back to that row can make it collide with the plate it just cleared.
        if (box.y >= r.y + r.h + 1 || box.y <= r.y - box.h - 1) continue;
        check(box.x, r.x, r.w);
        if (stereo) check(box.rightX, r.rightX, r.w);
        if (left > roomLeft && right > roomRight) return false;
    }
    const float shift = left <= roomLeft ? -left : right;
    box.x += shift;
    if (stereo) box.rightX += shift;
    return true;
}

// Return false only for a remote name with no readable spot close to its owner.
inline bool placeName(NameRect& box, const NameRect* nearer, int count, bool stereo, float screenW, float pad,
                      bool crowdName = false) {
    bool blocked;
    box.y = nameTop(box, nearer, count, stereo, &blocked);
    if (!blocked) return true;
    if (nudgeName(box, nearer, count, stereo, screenW, pad)) return true;
    if (!crowdName) return true; // Keep the existing anchor fallback for required labels.

    // Try a combined lift and nudge only when both ordinary placements failed.
    // A new opening starts just above a nearer plate. Pick the lowest clear
    // row within three single-line steps (52 px), regardless of depth order.
    const NameRect anchor = box;
    const float top = std::max(pad, anchor.y - 52.0f);
    float best = -1;
    for (int i = 0; i < count; ++i) {
        const float above = nearer[i].y - box.h - 1;
        if (above < top || above >= anchor.y || above <= best) continue;
        NameRect candidate = anchor;
        candidate.y = above;
        if (nudgeName(candidate, nearer, count, stereo, screenW, pad)) {
            box = candidate;
            best = above;
        }
    }
    return best >= 0;
}
} // namespace tt::ui
