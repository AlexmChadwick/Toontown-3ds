#pragma once

#include "core/input_types.h"

namespace tt::input {

// aptMainLoop can deliver both wake and restore before the next HID scan.
// Only sleep invalidates the socket. Consume the stronger event once.
enum class Resume { None, Home, Wake };

class ResumeState {
public:
    void restore() {
        if (pending_ == Resume::None) pending_ = Resume::Home;
    }
    void wake() { pending_ = Resume::Wake; }
    Resume take() {
        const Resume event = pending_;
        pending_ = Resume::None;
        return event;
    }

private:
    Resume pending_ = Resume::None;
};

constexpr int kDeadzone = 24;
constexpr int kFullScale = 150;

constexpr float axis(int16_t v) {
    if (v >= kFullScale) return 1.0f;
    if (v <= -kFullScale) return -1.0f;
    if (v > kDeadzone) return float(v - kDeadzone) / (kFullScale - kDeadzone);
    if (v < -kDeadzone) return float(v + kDeadzone) / (kFullScale - kDeadzone);
    return 0.0f;
}

// One navigation step per edge. Preserve diagonal holds for continuous controls.
inline void filterDirections(u32& held, u32& down) {
    constexpr u32 vertical = KEY_DUP | KEY_DDOWN, horizontal = KEY_DLEFT | KEY_DRIGHT;
    if ((held & vertical) == vertical) held &= ~vertical;
    if ((held & horizontal) == horizontal) held &= ~horizontal;
    down &= held;
    if (down & vertical) down &= ~horizontal;
}

// Only hardware samples pass through this filter. Scripted taps can still be down-only.
class Filter {
public:
    void sample(bool resumed, u32& held, u32& down, touchPosition& point,
                circlePosition& pad, circlePosition& camera) {
        if (resumed) {
            blocked_ = held;
            padBlocked_ = cameraBlocked_ = true;
            touching_ = false;
        }
        blocked_ &= held;
        held &= ~blocked_;
        filterDirections(held, down);
        rearm(padBlocked_, pad);
        rearm(cameraBlocked_, camera);

        // Wait for the first real coordinate. A bad trailing sample must
        // neither move a drag nor simulate a release and another press.
        down &= ~KEY_TOUCH;
        if (!(held & KEY_TOUCH)) {
            touching_ = false;
            point = {};
        } else if ((point.px || point.py) && point.px < 320 && point.py < 240) {
            if (!touching_) down |= KEY_TOUCH;
            touching_ = true;
            last_ = point;
        } else {
            if (!touching_) held &= ~KEY_TOUCH;
            point = touching_ ? last_ : touchPosition{};
        }
    }

private:
    static void rearm(bool& blocked, circlePosition& stick) {
        if (!blocked) return;
        blocked = axis(stick.dx) != 0 || axis(stick.dy) != 0;
        stick = {};
    }
    u32 blocked_ = 0;
    bool padBlocked_ = false, cameraBlocked_ = false, touching_ = false;
    touchPosition last_{};
};

constexpr int kTapSlop = 8;

struct Tap {
    touchPosition start{}, last{};
    bool tracking = false, released = false;

    void update(u32 down, u32 held, touchPosition point) {
        if (down & KEY_TOUCH) {
            start = last = point;
            tracking = true;
        }
        released = tracking && !(held & KEY_TOUCH);
        if (!(held & KEY_TOUCH)) tracking = false;
        if (tracking) {
            last = point;
            const float dx = last.px - start.px, dy = last.py - start.py;
            if (dx * dx + dy * dy > kTapSlop * kTapSlop) tracking = false;
        }
    }

    bool inside(float x, float y, float w, float h) const {
        const auto contains = [&](touchPosition p) {
            return p.px >= x && p.px < x + w && p.py >= y && p.py < y + h;
        };
        return contains(start) && contains(last);
    }
};

} // namespace tt::input
