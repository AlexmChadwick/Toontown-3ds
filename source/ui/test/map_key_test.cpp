// c++ -std=c++17 -Wall -Wextra -I source source/ui/test/map_key_test.cpp -o /tmp/map_key_test
#include "ui/map_key.h"
#include "ui/panel_geometry.h"

#include <cassert>

int main() {
    using namespace tt::ui;
    for (float top : {9.0f, 32.0f}) { // Map tab, then Shtiker Book
        const float height = 139 - top;
        for (int count = 0; count <= 7; ++count) {
            for (int halfWidth = 1; halfWidth <= 604; ++halfWidth) {
                const float width = halfWidth * 0.5f;
                MapKey k(9, top, 302, height, width, count);
                assert(k.mapX >= 9 && k.mapX + width <= 311);
                if (!count || width > 232) {
                    assert(k.w == 0 && k.mapX + width * 0.5f == 160);
                    continue;
                }
                assert(k.mapX + width + 4 <= k.x && k.x + k.w <= 311);
                assert(k.y >= top && k.y + k.h <= 139);
                assert(k.iconX - 4 >= k.x && k.iconX + 4 < k.textX);
                assert(k.textWidth >= 47 && k.textX + k.textWidth < k.x + k.w);
                assert(k.scale >= 0.42f && 30 * k.scale <= k.step);
                if (width == height && top == 9) assert(k.scale == 0.5f);
                for (int i = 0; i < count; ++i) {
                    const float y = k.y + 4 + (i + 0.5f) * k.step;
                    assert(y - 7 >= k.y && y + 7 <= k.y + k.h);
                }
                const MapRect map{k.mapX, top, width, height};
                for (float r : {4.0f, 13.0f}) {
                    float x = map.x + width, y = 139;
                    if (map.marker(&x, &y, r)) {
                        assert(x + r <= k.x - 4 && y + r <= 139);
                    }
                }
            }
        }
    }
}
