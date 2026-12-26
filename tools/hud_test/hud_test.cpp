// Host tests for the 320x240 bottom screen: widget bounds, touch areas and text room for
// the Laff meter, gag counts and the Map chips. Text widths come from the glyph advances
// in romfs/baked/fonts/impress.bcfnt, scaled as citro2d does (30 px / cell height).
// Run from the repository root (tools/hud_test/run.sh does).
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "quest/quest_text.h"
#include "ui/focus.h"
#include "ui/gag_data.h"
#include "ui/hud_layout.h"
#include "ui/laff_labels.h"
#include "ui/map_key.h"
#include "ui/pad_tables.h"
#include "ui/shop_rules.h"

using namespace tt::ui;
namespace layout = tt::ui::layout;
namespace pad = tt::ui::pad;

namespace {

int gFailures = 0;
int gChecks = 0;

#define CHECK(cond)                                                     \
    do {                                                                \
        ++gChecks;                                                      \
        if (!(cond)) {                                                  \
            ++gFailures;                                                \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        }                                                               \
    } while (0)

// theme.h needs citro2d; these are its two smallest rules.
constexpr float kTextTiny = 0.36f;
constexpr float kTextSmall = 0.40f;

class Font {
public:
    bool load(const char* path) {
        FILE* f = std::fopen(path, "rb");
        if (!f) return false;
        int c;
        while ((c = std::fgetc(f)) != EOF) data_.push_back(uint8_t(c));
        std::fclose(f);
        if (data_.size() < 52 || std::memcmp(data_.data(), "CFNT", 4)) return false;
        const size_t finf = u16(6);
        alter_ = u16(finf + 10);
        const size_t glyphs = u32(finf + 16);
        cellH_ = data_[glyphs + 1];
        for (size_t o = u32(finf + 20); o; o = u32(o + 4)) { // CWDH: left, glyph width, advance
            for (int i = u16(o), n = 0; i <= u16(o + 2); ++i, ++n) advance_[i] = data_[o + 8 + 3 * n + 2];
        }
        for (size_t o = u32(finf + 24); o; o = u32(o + 8)) { // CMAP
            const int begin = u16(o), end = u16(o + 2), method = u16(o + 4);
            const size_t q = o + 12;
            if (method == 0) {
                for (int ch = begin; ch <= end; ++ch) glyph_[ch] = u16(q) + ch - begin;
            } else if (method == 1) {
                for (int ch = begin; ch <= end; ++ch) {
                    const int g = u16(q + 2 * (ch - begin));
                    if (g != 0xFFFF) glyph_[ch] = g;
                }
            } else {
                for (int i = 0; i < u16(q); ++i) glyph_[u16(q + 2 + 4 * i)] = u16(q + 4 + 4 * i);
            }
        }
        return cellH_ > 0 && !glyph_.empty();
    }
    float width(const char* s, float scale) const {
        float sum = 0;
        for (; *s; ++s) {
            const auto g = glyph_.find(uint8_t(*s));
            const auto a = advance_.find(g == glyph_.end() ? alter_ : g->second);
            sum += a == advance_.end() ? 0 : a->second;
        }
        return sum * 30.0f / cellH_ * scale;
    }
    // theme::textFit / textCentered: the scale actually drawn.
    float fitted(const char* s, float scale, float maxW) const {
        const float w = width(s, scale);
        return w > maxW ? scale * maxW / w : scale;
    }

private:
    int u16(size_t o) const { return data_[o] | data_[o + 1] << 8; }
    size_t u32(size_t o) const { return size_t(u16(o)) | size_t(u16(o + 2)) << 16; }
    std::vector<uint8_t> data_;
    std::map<int, int> glyph_, advance_;
    int alter_ = 0, cellH_ = 0;
};

// Every whole pixel a touch can report inside the drawn rectangle reaches `id`.
bool coversDrawn(const FocusGroup& group, int id, float x, float y, float w, float h) {
    for (int py = int(y); py < y + h; ++py)
        for (int px = int(x); px < x + w; ++px) {
            const int i = group.itemAt(float(px), float(py));
            if (i < 0 || group.item(i).id != id) return false;
        }
    return true;
}

void testFont(const Font& font) {
    // Guard the parser: ImpressBT has proportional digits, and scale is linear.
    CHECK(font.width("0", 1) > font.width("1", 1) && font.width("1", 1) > 0);
    CHECK(font.width("00", 0.5f) == font.width("0", 1));
}

void testToonBook() {
    using namespace pad::toon;
    FocusGroup online, offline;
    pad::buildToonTab(online, true);
    pad::buildToonTab(offline, false);
    // The pill is drawn at exactly this rectangle (render/ui.cpp drawToon).
    CHECK(coversDrawn(online, kIdBook, kBookX, kBookY, kBookW, kBookH));
    CHECK(kBookX >= pad::kLaffPocketW && kBookX + kBookW <= layout::kBottomW);
    CHECK(kBookY + kBookH <= pad::kTabBarY);
    // Online there are no hidden colour swatches; offline there is no hidden book button.
    CHECK(online.count() == 1);
    CHECK(offline.indexOf(kIdBook) < 0);
    // The colour targets are drawn 30 px tall.
    for (int i = 0; i < 3; ++i)
        CHECK(coversDrawn(offline, kIdTarget0 + i, kTargetX + i * kTargetStep, kTargetY, kTargetW, 30));
}

void testGagCounts(const Font& font) {
    namespace cell = layout::countercell;
    // Six regular levels fit the panel; the seventh gag is not for sale.
    constexpr int kCols = tt::shop::kRegularLevels;
    CHECK(cell::kGridY + tt::gags::kTracks * cell::kCellH <= 181);
    for (int t = 0; t < tt::gags::kTracks; ++t) {
        for (int l = 0; l < kCols; ++l) {
            const int x = int(cell::kGridX + l * cell::kCellW);
            const int y = int(cell::kGridY + t * cell::kCellH);
            for (int dy = -1; dy <= cell::kCellH; ++dy)
                for (int dx = -1; dx <= cell::kCellW; ++dx)
                    CHECK(cell::contains(x + dx, y + dy, t, l) ==
                          (dx >= 0 && dx < cell::kCellW && dy >= 0 && dy < cell::kCellH));
        }
    }
    CHECK(cell::kGridX + kCols * cell::kCellW <= layout::kBottomW - 1);
    CHECK(cell::kTextDx >= cell::kIconDx + cell::kIconSize);
    for (int t = 0; t < tt::gags::kTracks; ++t) {
        for (int row = 0; row < tt::gags::kCarryRows; ++row) {
            for (int l = 0; l < kCols; ++l) {
                const int max = tt::gags::kCarry[t][row][l];
                for (int have = 0; have <= max; ++have) {
                    char s[16];
                    std::snprintf(s, sizeof s, "%d/%d", have, max);
                    const float scale = font.fitted(s, cell::kTextScale, cell::kTextRoom);
                    CHECK(scale >= kTextTiny - 0.001f);
                    CHECK(cell::kTextDx + font.width(s, scale) <= cell::kMinDrawnW + 0.01f);
                }
            }
        }
    }
}

void testGagTable(const Font& font) {
    using namespace layout::gagtable;
    struct Page { float x, y, w, rowH, bottom; };
    const Page pages[] = {{kGagsX, kGagsY, kGagsW, kGagsRowH, pad::kLaffPocketTop},
                          {2 + kBookInset, 24 + kBookTop, 316 - 2 * kBookInset, kBookRowH, 212}};
    static const char* const kTitles[] = {"Toon-Up", "Trap", "Lure", "Sound", "Throw", "Squirt", "Drop"};
    for (const Page& p : pages) {
        CHECK(p.x >= 0 && p.x + p.w <= layout::kBottomW);
        CHECK(p.y + tt::gags::kTracks * p.rowH <= p.bottom);
        const float cw = cellWidth(p.w, tt::gags::kLevels);
        for (int n = 0; n <= 255; ++n) { // the badge holds the count at its drawn scale
            char s[8];
            std::snprintf(s, sizeof s, "%d", n);
            CHECK(font.width(s, kTextTiny) <= badgeWidth(unsigned(n)) - 1);
            CHECK(badgeWidth(unsigned(n)) + 2 <= cw);
        }
        // Experience: "exp/next" for every level step, and the uber countdown.
        for (int t = 0; t < tt::gags::kTracks; ++t) {
            for (int l = 1; l < tt::gags::kLevels; ++l) {
                char s[24];
                const int next = tt::gags::kLevelExp[t][l];
                std::snprintf(s, sizeof s, "%d/%d", next - 1, next);
                CHECK(font.width(s, kTextTiny) <= kExpW);
            }
        }
        CHECK(font.width("500 to Go!", kTextTiny) <= kExpW);
    }
    for (const char* title : kTitles) CHECK(font.width(title, kTextSmall) <= kPillTextRoom);
}

void testLaff(const Font& font) {
    using namespace layout::pocket;
    for (int y = 0; y < 240; ++y)
        for (int x = 0; x < 320; ++x)
            CHECK(contains(x, y) == (x < 62 && y >= 176));
    CHECK(font.width("Laff  137 / 137", 0.48f) <= layout::kBottomW - 196 - 12);
    for (int max = 15; max <= 137; ++max) {
        for (int hp = 0; hp <= max; ++hp) {
            char a[8], b[8];
            std::snprintf(a, sizeof a, "%d", hp);
            std::snprintf(b, sizeof b, "%d", max);
            const float wa = font.width(a, 1), wb = font.width(b, 1);
            // Include both pulse extrema and the outline on each eye.
            for (float size : {kSize * 0.667f, kSize, kSize * 1.333f}) {
                const float x0 = kCenterX - size * 0.5f;
                const LaffLabels l = laffLabels(size, wa, wb);
                CHECK(x0 + l.hpX - 1 >= 0);
                CHECK(x0 + l.maxX + wb * l.scale + 1.5f <= pad::kLaffPocketW);
                CHECK(l.hpX + wa * l.scale + 2.5f <= l.maxX);
                for (float anchor : {kLaffHpLabel[1], kLaffMaxLabel[1]}) {
                    const float cy = kCenterY + (anchor - 0.5f) * size;
                    CHECK(cy - 15 * l.scale - 1 >= pad::kLaffPocketTop);
                    CHECK(cy + 15 * l.scale + 1.5f <= layout::kBottomH);
                }
            }
        }
    }
}

void testMapChips(const Font& font) {
    using namespace pad::hoods;
    for (const char* s : layout::place::kHoodShort) CHECK(font.width(s, 0.48f) <= kHoodW - 10);
    for (float homeX : {kTabHomeX, kBookHomeX}) {
        FocusGroup g;
        pad::buildHoodRow(g, homeX);
        // Drawn faces: map_view.cpp drawHoodControls.
        for (int i = 0; i < kCount; ++i) CHECK(coversDrawn(g, i, i * kHoodW + 2, kRowY, kHoodW - 4, kRowH - 2));
        CHECK(coversDrawn(g, kIdHome, homeX, kHomeY, kHomeW, kHomeH - 3));
        CHECK(kCount * kHoodW == layout::kBottomW);
        CHECK(kRowY + kRowH <= pad::kLaffPocketTop);
        for (int px = 0; px < 320; ++px) {
            CHECK(g.itemAt(px, kRowY - 1) < 0 && g.itemAt(px, kRowY + kRowH) < 0);
            CHECK(g.itemAt(px, kRowY) == g.indexOf(int(px / kHoodW)));
        }
        CHECK(g.itemAt(homeX - 1, kHomeY) < 0 && g.itemAt(homeX + kHomeW, kHomeY) < 0);
        CHECK(kRowY + kRowH <= kHomeY);
        CHECK(kHomeY + kHomeH <= pad::kTabBarY);
        for (const char* s : {"Go Home", "Playground", "Cog HQ"}) CHECK(font.width(s, 0.5f) <= kHomeW - 12);

        const float x = layout::place::labelX(homeX, kHomeW), w = layout::place::labelWidth(homeX, kHomeW);
        CHECK(x >= homeX + kHomeW && x + w <= layout::kBottomW);
        const float room = layout::place::textRoom(w);
        CHECK(room <= w - 4);
        // Every place title the game can put there stays readable.
        std::set<std::string> titles = {"Indoors", "Toontown"};
        for (int zone = 1; zone <= 0xFFFF; ++zone)
            if (const char* title = tt::quest::placeTitle(zone)) titles.insert(title);
        CHECK(titles.size() > 450);
        CHECK(titles.count("Timbre! Equipment for the Singing Lumberjack") == 1);
        for (const std::string& t : titles) {
            const float scale = font.fitted(t.c_str(), layout::place::kTextScale, room);
            if (scale < kTextTiny) std::printf("small title %.3f: %s\n", scale, t.c_str());
            CHECK(scale >= kTextTiny);
        }
    }
    CHECK(kTabHomeX >= pad::kLaffPocketW); // the tab's Home button clears the laff pocket
}

void testMapKey(const Font& font) {
    static const char* const kLegend[] = {"You", "Toons", "Toon HQ", "Shops", "Trolley", "Fishing", "Tunnels"};
    // Map tab (4, 4, 312, 140) and book page (4, 27, 312, 117), less the 5 px paper margin.
    const float areas[][2] = {{9, 130}, {32, 107}};
    for (const auto& area : areas) {
        for (float mapW = 60; mapW <= 302; mapW += 1) {
            for (int rows = 1; rows <= 7; ++rows) {
                const MapKey key(9, area[0], 302, area[1], mapW, rows);
                if (key.w <= 0) continue;
                CHECK(key.x >= key.mapX + mapW && key.x + key.w <= 9 + 302);
                CHECK(key.y >= area[0] && key.y + key.h <= area[0] + area[1]);
                for (const char* s : kLegend) CHECK(font.fitted(s, key.scale, key.textWidth) >= kTextTiny - 0.001f);
            }
        }
    }
}

} // namespace

int main() {
    Font font;
    if (!font.load("romfs/baked/fonts/impress.bcfnt")) {
        std::printf("FAIL: cannot read romfs/baked/fonts/impress.bcfnt\n");
        return 1;
    }
    testFont(font);
    testToonBook();
    testGagCounts(font);
    testGagTable(font);
    testLaff(font);
    testMapChips(font);
    testMapKey(font);
    std::printf("hud_test: %d checks, %d failures\n", gChecks, gFailures);
    return gFailures ? 1 : 0;
}
