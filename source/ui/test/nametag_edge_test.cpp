#include "ui/nametag_layout.h"
#include <cassert>

using namespace tt::ui;

int main() {
    // Above these tags there is no room for another row.
    NameRect near[] = {{100, 4, 40, 16, 115}, {186, 4, 60, 16, 205}};
    NameRect mono{136, 4, 50, 16, 0};
    placeName(mono, near, 1, false, 400, 2);
    assert(mono.x == 142 && mono.rightX == 0 && mono.y == 4);
    // The right eye needs another three pixels. Keep the original disparity.
    NameRect stereo{136, 4, 50, 16, 148};
    placeName(stereo, near, 1, true, 400, 2);
    assert(stereo.x == 145 && stereo.rightX == 157 && stereo.y == 4);
    NameRect reverse{54, 4, 50, 16, 72};
    placeName(reverse, near, 1, true, 400, 2);
    assert(reverse.x == 45 && reverse.rightX == 63);
    // A nudge that would obscure a different tag is rejected.
    NameRect blocked{136, 4, 50, 16, 148};
    placeName(blocked, near, 2, true, 400, 2);
    assert(blocked.x == 136 && blocked.rightX == 148);
    NameRect edge{3, 2, 48, 16, 12}, other{50, 2, 80, 16, 54};
    placeName(edge, &other, 1, true, 400, 2);
    assert(edge.x == 3 && edge.rightX == 12);
    // Exhaust the upper-edge range, including a tag clamped in one eye only.
    int moved = 0;
    for (int x = 2; x <= 348; ++x) {
        for (int dx = -20; dx <= 20; ++dx) {
            const int rx = std::clamp(x + dx, 2, 348);
            NameRect box{float(x), 2, 50, 16, float(rx)};
            placeName(box, near, 2, true, 400, 2);
            const float shift = box.x - x;
            assert(box.y == 2 && box.rightX - rx == shift);
            assert(box.x >= 2 && box.rightX >= 2 && box.x <= 348 && box.rightX <= 348);
            if (!shift) continue;
            ++moved;
            assert(shift >= -12.5f && shift <= 12.5f);
            for (const auto& r : near) {
                assert(box.x + 52 <= r.x || box.x >= r.x + r.w + 2);
                assert(box.rightX + 52 <= r.rightX || box.rightX >= r.rightX + r.w + 2);
            }
        }
    }
    assert(moved > 0);
    // Preserve vertical placement and shared rows whenever available.
    NameRect normal{136, 60, 50, 16, 148}, row{100, 60, 40, 16, 115};
    placeName(normal, &row, 1, true, 400, 2);
    assert(normal.x == 136 && normal.rightX == 148 && normal.y == 43);
}
