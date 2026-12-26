// Bottom-screen widget geometry shared by the panels and tools/hud_test, so the host can
// check bounds, hit areas and text room without citro2d.
#pragma once

#include "ui/pad_tables.h"

namespace tt::ui::layout {

constexpr float kBottomW = pad::kScreenW, kBottomH = 240.0f;

namespace pocket {
constexpr float kSize = 72.0f; // Atlas cell, including transparent margins.
constexpr float kCenterX = pad::kLaffPocketW * 0.5f - 1;
constexpr float kCenterY = (pad::kLaffPocketTop + kBottomH) * 0.5f + 1;
constexpr bool contains(int x, int y) {
    return x >= 0 && x < pad::kLaffPocketW && y >= pad::kLaffPocketTop && y < kBottomH;
}
} // namespace pocket

// ---- Gag Shop and minigame purchase cells: icon, then "have/max" ----
namespace countercell {
constexpr float kGridX = 64, kGridY = 26, kCellW = 42, kCellH = 22;
constexpr bool contains(int x, int y, int track, int level) {
    const float left = kGridX + level * kCellW, top = kGridY + track * kCellH;
    return x >= left && x < left + kCellW && y >= top && y < top + kCellH;
}
// The shop draws a cell 41 px wide, the minigame purchase 40 px. Text must fit the narrower.
constexpr float kMinDrawnW = kCellW - 2.0f;
constexpr float kIconDx = 1.0f, kIconSize = 14.0f;
constexpr float kTextDx = kIconDx + kIconSize;
constexpr float kTextRoom = kMinDrawnW - kTextDx;
constexpr float kTextScale = 0.4f;
} // namespace countercell

// ---- The gag table (Gags tab and the book's Gags page) ----
namespace gagtable {
constexpr float kPillW = 62.0f, kExpW = 56.0f, kGap = 3.0f;
constexpr float kPillTextRoom = kPillW - 10.0f;
constexpr float cellWidth(float w, int levels) { return (w - kPillW - kExpW - 2 * kGap) / levels; }
constexpr float badgeWidth(unsigned count) { return count >= 100 ? 18.0f : count >= 10 ? 13.0f : 8.0f; }
// Gags tab, then the book page.
constexpr float kGagsX = 9.0f, kGagsY = 27.0f, kGagsW = kBottomW - 18.0f, kGagsRowH = 21.0f;
constexpr float kBookInset = 5, kBookTop = 24, kBookRowH = 22;
} // namespace gagtable

// ---- The place name beside Go Home under the map ----
namespace place {
inline constexpr const char* kHoodShort[] = {"TTC", "DD", "DG", "MM", "BR", "DL", "AA", "GS"};
static_assert(sizeof kHoodShort / sizeof *kHoodShort == pad::hoods::kCount);
constexpr float labelX(float homeX, float homeW) { return homeX + homeW + 6.0f; }
constexpr float labelWidth(float homeX, float homeW) { return kBottomW - 4.0f - labelX(homeX, homeW); }
// Only the paper's 2 px edge is kept clear: the longest building title must stay readable.
constexpr float textRoom(float labelW) { return labelW - 4.0f; }
constexpr float kTextScale = 0.5f;
} // namespace place

} // namespace tt::ui::layout
