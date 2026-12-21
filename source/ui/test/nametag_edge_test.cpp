#include "ui/nametag_layout.h"
#include <cassert>

using namespace tt::ui;

static void checkCrowd() {
    // 48 peers outside the back HQ door. Reconstruct the nine projected
    // anchors in depth order from the stereo pair before any row changes.
    // Runner 39 was covered by Benny Gold, Runner 41 by Test Toon and 40.
    constexpr NameRect hq[] = {
        {168.72f, 86.43f, 53.11f, 16.065f, 178.16f}, // local
        {16.29f, 101.22f, 60.95f, 16.065f, 25.73f},  // Benny Gold
        {319.20f, 43.03f, 49.19f, 16.065f, 328.64f}, // Ivy Rose
        {2, 87.03f, 57.90f, 16.065f, 10.03f},        // Runner 38, left eye clamped
        {43.35f, 103.42f, 57.90f, 16.065f, 54.64f},  // Runner 39
        {87.22f, 95.77f, 57.90f, 16.065f, 98.54f},   // Runner 40
        {125.64f, 97.61f, 58.77f, 16.065f, 136.96f}, // Sunny Red
        {203.39f, 97.66f, 60.52f, 16.065f, 214.72f}, // Poppy Blue
        {124.63f, 94.63f, 54.85f, 16.065f, 136.00f}, // Runner 41
    };
    for (bool stereo : {false, true}) {
        // Small common movements must not change rows or disparity.
        for (float dx : {0.0f, 0.25f, 0.5f, 1.0f}) {
            NameRect rows[9];
            for (int i = 0; i < 9; ++i) {
                NameRect b = hq[i];
                b.x = (stereo ? b.x : (b.x + b.rightX) * 0.5f) + dx;
                b.rightX = stereo ? b.rightX + dx : 0;
                const NameRect anchor = b;
                assert(placeName(b, rows, i, stereo, 400, 2, i != 0));
                assert(b.x == anchor.x && b.rightX == anchor.rightX);
                assert(b.y >= 2 && b.y <= anchor.y && anchor.y - b.y <= 52);
                for (int j = 0; j < i; ++j) {
                    const NameRect& r = rows[j];
                    if (b.y + b.h + 0.99f <= r.y || r.y + r.h + 0.99f <= b.y) continue;
                    assert(b.x + b.w + 1.99f <= r.x || r.x + r.w + 1.99f <= b.x);
                    if (stereo) assert(b.rightX + b.w + 1.99f <= r.rightX || r.rightX + r.w + 1.99f <= b.rightX);
                }
                rows[i] = b;
            }
            assert(rows[0].y == hq[0].y && rows[1].y == hq[1].y);
            assert(rows[4].y > 67 && rows[4].y < 68 && rows[8].y > 52 && rows[8].y < 53);
        }
    }

    // Prefer a nudge on the closest raised row to moving up two rows.
    NameRect pair[] = {{136, 85, 50, 16, 146}, {100, 68, 40, 16, 112}};
    for (int i = 0; i < 2; ++i) {
        NameRect b{136, 85, 50, 16, 146};
        assert(placeName(b, pair, 2, true, 400, 2, true));
        assert(b.y == 68 && b.x == 144 && b.rightX == 154);
        std::swap(pair[0], pair[1]);
    }

    // The fifth coincident name cannot stay close to the head. Only a
    // remote name may yield. Keep a popup or the local label at its anchor.
    NameRect stack[4];
    NameRect b{100, 85, 60, 16, 110};
    for (int i = 0; i < 4; ++i) {
        stack[i] = b;
        assert(placeName(stack[i], stack, i, true, 400, 2, true));
        assert(stack[i].y == 85 - i * 17);
    }
    assert(!placeName(b, stack, 4, true, 400, 2, true));
    assert(placeName(b, stack, 4, true, 400, 2));
    assert(b.y == 85 && b.x == 100 && b.rightX == 110);
}

int main() {
    checkCrowd();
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
