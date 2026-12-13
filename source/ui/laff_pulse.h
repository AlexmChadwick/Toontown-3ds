#pragma once

#include <cstdint>

namespace tt::ui {

// LaffMeter.animatedEffect: grow on a heal or shrink on damage, then ease back.
class LaffPulse {
public:
    float update(int hp);

    template<class Clock>
    float update(int hp, Clock now) {
        // Signed server HP can go negative. All sad values show the same
        // frown, and -1 is reserved here for the very first observation.
        if (hp < 0) hp = 0;
        const int previous = lastHp_;
        lastHp_ = hp;
        if (previous >= 0 && hp != previous) {
            change_ = hp > previous ? 0.333f : -0.333f;
            startMs_ = now();
            return 1.0f;
        }
        if (change_ == 0) return 1.0f;
        const uint64_t elapsed = now() - startMs_;
        if (elapsed >= 400) {
            change_ = 0;
            return 1.0f;
        }
        // Both halves share the same parabola, peaking at 200 ms.
        const float t = (static_cast<float>(elapsed) - 200.0f) * 0.005f;
        return 1.0f + change_ * (1.0f - t * t);
    }

private:
    uint64_t startMs_ = 0;
    int lastHp_ = -1;
    float change_ = 0;
};

} // namespace tt::ui
