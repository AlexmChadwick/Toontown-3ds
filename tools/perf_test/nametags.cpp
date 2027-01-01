#include "ui/name_colors.h"
#include "ui/nametag_layout.h"
#include "ui/name_plate.h"
#include <cassert>
#include <cmath>
#include <cstdio>
using namespace tt::ui;

// WCAG relative luminance and contrast ratio, as in net/groups_logic.h.
static double channelToLinear(double c) {
    return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}
static double relativeLuminance(double r, double g, double b) {
    return 0.2126 * channelToLinear(r / 255.0) + 0.7152 * channelToLinear(g / 255.0) +
           0.0722 * channelToLinear(b / 255.0);
}
static double contrastRatio(double r1, double g1, double b1, double r2, double g2, double b2) {
    const double la = relativeLuminance(r1, g1, b1);
    const double lb = relativeLuminance(r2, g2, b2);
    const double hi = la > lb ? la : lb;
    const double lo = la > lb ? lb : la;
    return (hi + 0.05) / (lo + 0.05);
}

// Decode one PICA RGBA4 plate texel: R in bits 12-15, G in 8-11, B in 4-7, A in 0-3.
static void decodePlate(uint16_t v, double& r, double& g, double& b, double& a) {
    r = ((v >> 12) & 0xF) * 17.0;
    g = ((v >> 8) & 0xF) * 17.0;
    b = ((v >> 4) & 0xF) * 17.0;
    a = (v & 0xF) / 15.0;
}

// The NPC name color must keep 4.5:1 against the plate composited over any scene.
// The plate is white to #EEFFFF at 13/15 alpha (name_plate.h), so the scene shows
// through. Test every interior plate row over black, white, grass and sky.
static void checkNpcContrast() {
    const uint32_t abgr = kNameColorNpc;
    const double tr = (abgr >> 0) & 0xFF, tg = (abgr >> 8) & 0xFF, tb = (abgr >> 16) & 0xFF;
    struct Bg {
        const char* name;
        double r, g, b;
    };
    static const Bg kBackgrounds[] = {
        {"black", 0, 0, 0},
        {"white", 255, 255, 255},
        {"grass", 60, 120, 50},
        {"sky", 110, 170, 230},
    };
    // Every distinct interior plate color the name text can sit on. The text starts
    // at kNameInset (5 px) from the plate edge, past the rounded rim (0x99cd, 0x446c),
    // so only the interior rows matter. The bottom row (0xcdfd) is the darkest.
    static const uint16_t kPlateRows[] = {0xfffd, 0xeffd, 0xcdfd};
    for (const Bg& bg : kBackgrounds) {
        for (uint16_t row : kPlateRows) {
            double pr, pg, pb, pa;
            decodePlate(row, pr, pg, pb, pa);
            const double cr = pr * pa + bg.r * (1.0 - pa);
            const double cg = pg * pa + bg.g * (1.0 - pa);
            const double cb = pb * pa + bg.b * (1.0 - pa);
            const double ratio = contrastRatio(tr, tg, tb, cr, cg, cb);
            std::fprintf(stderr, "npc contrast %-6s plate %04x: %.2f\n", bg.name, row, ratio);
            assert(ratio >= 4.5);
        }
    }
}

int main() {
    checkNpcContrast();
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
