#include "ui/map_controls.h"
#include <cassert>

int main() {
    using namespace tt::ui::controls;
    uint32_t image[kWidth * kHeight] = {};
    bool seen[kWidth * kHeight] = {};
    paint(image);
    for (const Sprite& s : kFaces) {
        for (int y = -1; y <= s.h; ++y) {
            for (int x = -1; x <= s.w; ++x) {
                const int i = offset(s.x + x, s.y + y);
                assert(i >= 0 && i < kWidth * kHeight && !seen[i]);
                seen[i] = true;
                const uint32_t c = image[i];
                assert(c == image[offset(s.x + s.w - x - 1, s.y + y)]);
                if (x == -1 || x == s.w || y == -1 || y == s.h) assert(!(c & 255));
                if (x >= s.radius && x < s.w - s.radius) {
                    assert(c == image[offset(s.x + s.w / 2, s.y + y)]);
                    if (y >= 0 && y < s.h) assert((c & 255) == 255);
                }
            }
        }
    }
}
