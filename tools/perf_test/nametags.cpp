#include "ui/nametag_layout.h"
#include <cassert>
using namespace tt::ui;
int main() {
    // Loopy Lane after the TTC tunnel. A Cog stands behind the local Toon.
    NameRect near[] = {{173, 85, 54, 16}, {185, 68, 74, 16}};
    NameRect cog{185, 87, 74, 16};
    assert(nameTop(cog, near, 0) == 87);
    assert(nameTop(cog, near, 1) == 68);
    assert(nameTop(cog, near, 2) == 87); // avoid a detached label in a crowd
    NameRect reverse[] = {near[1], near[0]};
    assert(nameTop(cog, reverse, 2) == 87);
    assert(nameTop({240, 87, 74, 16}, near, 1) == 87);
    assert(nameTop({180, 109, 74, 16}, near, 1) == 109);
    assert(nameTop({180, 5, 74, 16}, near, 1) == 5);
    NameRect fractional{0, 46.407f, 10, 14.4f};
    const float y = nameTop({0, 50, 10, 14.4f}, &fractional, 1);
    assert(y > 31.0f && y < 31.01f);
    NameRect edge{180, 10, 54, 16};
    assert(nameTop({180, 12, 74, 16}, &edge, 1) == 12);
}
