#include "ui/laff_labels.h"
#include <algorithm>
#include <cassert>
#include <cmath>

int main() {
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
