#include "ui/nametag_layout.h"
#include "ui/name_plate.h"
#include <cassert>
using namespace tt::ui;
int main() {
    constexpr auto texels = plate::pixels();
    bool seen[texels.size()] = {};
    for (int y = 0; y < plate::kHeight; ++y) {
        for (int x = 0; x < plate::kWidth; ++x) {
            const int i = plate::offset(x, y);
            assert(!seen[i]);
            seen[i] = true;
            assert(texels[i] == plate::pixel(plate::kWidth - 1 - x, y));
            if (x >= plate::kCap - 1 && x <= plate::kWidth - plate::kCap)
                assert(texels[i] == plate::pixel(plate::kCap, y));
        }
    }
    assert((texels[0] & 15) == 0 && (texels[plate::offset(16, 8)] & 15) >= 12);

    // Loopy Lane after the TTC tunnel. A Cog stands behind the local Toon.
    NameRect near[] = {{173, 85, 54, 16, 0}, {185, 68, 74, 16, 0}};
    NameRect cog{185, 87, 74, 16, 0};
    assert(nameTop(cog, near, 0) == 87);
    assert(nameTop(cog, near, 1) == 68);
    assert(nameTop(cog, near, 2) == 87); // avoid a detached label in a crowd
    NameRect reverse[] = {near[1], near[0]};
    assert(nameTop(cog, reverse, 2) == 87);
    assert(nameTop({240, 87, 74, 16, 0}, near, 1) == 87);
    assert(nameTop({180, 109, 74, 16, 0}, near, 1) == 109);
    assert(nameTop({180, 5, 74, 16, 0}, near, 1) == 5);
    NameRect fractional{0, 46.407f, 10, 14.4f, 0};
    const float y = nameTop({0, 50, 10, 14.4f, 0}, &fractional, 1);
    assert(y > 31.0f && y < 31.01f);
    NameRect edge{180, 10, 54, 16, 0};
    assert(nameTop({180, 12, 74, 16, 0}, &edge, 1) == 12);

    // Loopy stereo pair. Move the Cog sideways until just one eye needs
    // the raised row, even though the center view would leave a gap.
    NameRect toon{149, 85, 54, 16, 197};
    assert(nameTop({159, 87, 74, 16, 213}, &toon, 1, true) == 68);
    assert(nameTop({202, 87, 74, 16, 258}, &toon, 1, true) == 68); // left
    assert(nameTop({67, 87, 74, 16, 125}, &toon, 1, true) == 68);  // right
    // Equal disparity keeps a two-pixel gap despite overlapping swept bounds.
    assert(nameTop({205, 87, 74, 16, 253}, &toon, 1, true) == 87);
    // A clamped tag and a fixed screen-space popup.
    NameRect popup{55, 85, 16, 16, 55};
    assert(nameTop({2, 87, 48, 16, 9}, &popup, 1, true) == 68);
}
