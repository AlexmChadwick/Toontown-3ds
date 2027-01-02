#include "ui/laff_labels.h"
#include "ui/laff_pulse.h"
#include <algorithm>
#include <cassert>
#include <cmath>

static void testPulse() {
    tt::ui::LaffPulse pulse;
    uint64_t ms = 0;
    unsigned reads = 0;
    auto clock = [&] { ++reads; return ms; };
    assert(pulse.update(15, clock) == 1 && !reads);
    assert(pulse.update(-1, clock) == 1 && reads == 1);
    // The server may send a negative value and then zero for the same hit.
    // A change among sad values must not restart the pulse or count as a heal.
    for (ms = 1; ms <= 400; ++ms) {
        float t = static_cast<float>(ms) / 200.0f;
        const float amount = t < 1 ? 1 - (1 - t) * (1 - t) : 1 - (t - 1) * (t - 1);
        const float scale = pulse.update(ms & 1 ? 0 : -1, clock);
        assert(std::fabs(scale - (1 - 0.333f * amount)) < 0.00001f);
    }
    assert(reads == 401);
    for (int frame = 0; frame < 10000; ++frame) assert(pulse.update(-1, clock) == 1);
    assert(reads == 401);
    assert(pulse.update(1, clock) == 1);
    ms += 200;
    assert(std::fabs(pulse.update(1, clock) - 1.333f) < 0.00001f);
    ms += 200;
    assert(pulse.update(1, clock) == 1);
    assert(reads == 404);
    pulse = {};
    assert(pulse.update(-1, clock) == 1 && reads == 404);
    assert(pulse.update(15, clock) == 1);
    ms += 100;
    assert(pulse.update(15, clock) > 1);
    assert(pulse.update(12, clock) == 1);
    ms += 100;
    assert(pulse.update(12, clock) < 1);
    ms = 0;
    assert(pulse.update(12, clock) == 1);
}

int main() {
    testPulse();
    // Include pulse extrema for the 72 px pocket and 88 px top meter,
    // plus the expanded 176 px meter. Either eye may omit its number.
    for (float size : {48.0f, 72.0f, 88.0f, 96.0f, 117.0f, 176.0f, 235.0f}) {
        for (int hp = 0; hp <= 72; ++hp) {
            for (int maxHp = 0; maxHp <= 72; ++maxHp) {
                const auto pair = tt::ui::laffLabels(size, hp, maxHp);
                const float wider = std::max(hp, maxHp);
                float previous = std::max(0.34f, 0.7f * size / 72.0f);
                if (wider * previous > 0.215f * size) previous *= 0.215f * size / (wider * previous);
                assert(std::fabs(previous - pair.scale) < 0.00001f);
                assert(pair.hpX >= 1 && pair.maxX + pair.scale * maxHp <= size - 1.5f);
                if (!hp || !maxHp) continue;
                const float leftRim = pair.hpX + hp * pair.scale + 1.5f;
                const float rightRim = pair.maxX - 1;
                assert(rightRim - leftRim >= 1.499f);
                const float leftCenter = pair.hpX + 0.5f * hp * pair.scale;
                const float rightCenter = pair.maxX + 0.5f * maxHp * pair.scale;
                assert(std::fabs(leftCenter + rightCenter - 1.0056f * size) < 0.001f);
                assert(leftCenter >= size * 0.35f && rightCenter <= size * 0.655f);
            }
        }
    }
}
