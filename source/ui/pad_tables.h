// Focus tables: the button layout of every bottom-screen panel that the D-Pad can reach
// (docs/design/pad_navigation.md). Each builder fills a FocusGroup with the panel's
// controls, using the same rectangles the panel draws and (where noted) hit-tests for
// touch. Plain C++ with no citro2d, so tools/padnav_test checks every table on the host.
#pragma once

#include "ui/focus.h"

namespace tt::ui::pad {

constexpr float kScreenW = 320.0f;

// ---- Street battle (ui/battle_panel.cpp): cogs, the gag grid, Fire / Pass / Run / SOS, Continue ----
namespace battle {
constexpr int kMaxCogs = 4;
constexpr int kTracks = 7;
constexpr int kLevels = 7;
constexpr float kCogX = 2, kCogY = 17, kCogH = 32, kCogW = 78, kCogGap = 1;
// InventoryNew inside battle_gui's red BATTLE_Menu frame: one InventoryRow per track, the label
// end on the left and the seven gag buttons over the row's slots (InventoryRow's first slot sits
// 22% in, ui/inventory_art.h). The rows fill [kGridY, kGridY + kGridH).
constexpr float kFrameX = 1, kFrameY = 51, kFrameW = 318, kFrameH = 150;
constexpr float kRowX = 5, kRowW = 310, kGridY = 56, kGridH = 140;
constexpr float kGridX = 73, kCellW = 34, kCellGap = (kRowX + kRowW - kGridX - 7 * kCellW) / 7;
// A track still to earn keeps its labelled row, thin, so the earned rows get big buttons.
constexpr float kThinRowH = 11, kMaxRowH = 30, kRowGap = 1;
// The bottom strip. InventoryNew's battle buttons sit in a 2 x 2 block, as upstream: Fire and
// Pass above Run and SOS. In the SOS and Fire panels the block holds Back (and the SOS page).
constexpr float kBtnY = 203, kBtnH = 36;
constexpr float kSmallW = 54, kSmallH = 17, kSmallGap = 2;
constexpr float kFireX = 2, kPassX = kFireX + kSmallW + kSmallGap, kRunX = kFireX, kSosX = kPassX;
constexpr float kRow2Y = kBtnY + kSmallH + kSmallGap;
constexpr float kBackX = 2, kBackW = 2 * kSmallW + kSmallGap;
constexpr float kContinueX = 218, kContinueW = 100, kContinueY = kBtnY + 6, kContinueH = 30;
// TownBattleToonPanel: a laff card per toon right of the buttons (left of Continue in the reward).
constexpr float kToonsX = 116, kToonsRewardX = 2, kToonsW = 202, kToonsRewardW = 212;
// TownBattleSOSPanel's Rescued Toons: four cards a row, two rows a view, over the gag grid.
constexpr int kSosPerView = 8;
constexpr float kCardX = 2, kCardY = 62, kCardW = 76, kCardH = 64, kCardGap = 4;
// Gag ids are track * 10 + level (0..66); the rest sit above them.
constexpr int kIdCog0 = 100; // + cog index
constexpr int kIdPass = 200;
constexpr int kIdRun = 201;
constexpr int kIdContinue = 202;
constexpr int kIdFire = 203;
constexpr int kIdSos = 204;
constexpr int kIdBack = 205;
constexpr int kIdSosPage = 206;
constexpr int kIdSosCard0 = 300; // + card index within the view
constexpr int gagId(int track, int level) { return track * 10 + level; }
constexpr bool isGagId(int id) { return id >= 0 && id < kIdCog0; }
} // namespace battle
// Each track row's top and height: earned tracks (owned[t], all when null) share the grid up to
// kMaxRowH each, the rest are kThinRowH; the stack is centred in the grid.
void battleRows(const bool* owned, float* y, float* h);
// usable[track * kLevels + level]: the gag can be chosen now. owned: the tracks we have (rows).
void buildBattleInput(FocusGroup& group, int numCogs, const bool* cogActive, const bool* usable, bool canRun,
                      bool canFire = false, bool canSos = false, const bool* owned = nullptr);
// The SOS panel: `numCards` cards in this view (callable[i]: has calls left), Back and a page
// button when the Rescued Toons fill more than one view.
void buildBattleSos(FocusGroup& group, int numCards, const bool* callable, bool paged);
// The Fire panel (FireCogPanel): a Cog card per cog that can be fired, and Back.
void buildBattleFire(FocusGroup& group, int numCogs, const bool* fireable);
void buildBattleReward(FocusGroup& group);

// ---- NPC quest dialog (ui/quest_panel.cpp): quest cards, track cards, Cancel ----
namespace quest {
constexpr float kCardX = 4, kCardY = 26, kCardH = 58, kCardGap = 4;
constexpr float kTrackX = 4, kTrackColW = 158, kTrackW = 154, kTrackRowH = 40, kTrackH = 36;
constexpr float kCancelX = 110, kCancelY = 210, kCancelW = 100, kCancelH = 26;
constexpr int kIdNext = 98;   // the dialog pages' Next / Done button (same place as Cancel)
constexpr int kIdCancel = 99; // choices are 0..n-1
} // namespace quest
void buildQuestPages(FocusGroup& group);
void buildQuestChoices(FocusGroup& group, int numChoices);
void buildTrackChoices(FocusGroup& group, int numTracks);

// ---- Closet (ui/closet_panel.cpp): Done / Cancel ----
namespace closet {
constexpr float kBtnY = 196, kBtnH = 36, kBtnW = 76, kDoneX = 160, kCancelX = 240;
constexpr int kIdDone = 1;
constexpr int kIdCancel = 2;
} // namespace closet
void buildCloset(FocusGroup& group);

// ---- Tailor (ui/tailor_panel.cpp): shirt row, shorts row, Done / Cancel ----
namespace tailor {
constexpr float kTopY = 38, kBottomY = 104, kRowX = 4, kRowW = 312, kRowH = 62; // ClothesGUI shuffle rows
constexpr float kBtnY = 196, kBtnH = 36, kBtnW = 76, kDoneX = 160, kCancelX = 240;
constexpr int kIdShirt = 0;
constexpr int kIdShorts = 1;
constexpr int kIdDone = 2;
constexpr int kIdCancel = 3;
} // namespace tailor
void buildTailor(FocusGroup& group);

// ---- Gag Shop and minigame gag purchase (shop_panel.cpp, minigame_purchase_panel.cpp):
// the button row under the gag grid. The grid keeps its own D-Pad selection. ----
namespace counter {
constexpr float kBtnY = 202, kBtnH = 34;
constexpr float kMinusX = 4, kPlusX = 52, kBtnSmallW = 44;
constexpr float kDoneX = 176, kDoneW = 70, kCancelX = 250, kCancelW = 66;
constexpr int kIdMinus = 0;
constexpr int kIdPlus = 1;
constexpr int kIdDone = 2;
constexpr int kIdCancel = 3;
} // namespace counter
void buildCounterButtons(FocusGroup& group);

// ---- The tab bar (render/ui.cpp): the laff pocket at its left end, then the tabs ----
constexpr float kTabBarY = 208;
constexpr float kLaffPocketW = 62, kLaffPocketTop = 176; // tab panels keep this corner clear
// Labels alongside the meter. Leave four pixels between adjacent columns.
struct TabLine {
    float x, y, right = kScreenW - 4;
};
constexpr float kBesideLaff = kLaffPocketW + 4;
constexpr int kProfileSlots = 15;
constexpr TabLine profileLine(int slot) {
    constexpr int rows = 5;
    constexpr float pitch = (kScreenW - kBesideLaff) / 3;
    const float x = kBesideLaff + (slot / rows) * pitch;
    return {x, 143.0f + (slot % rows) * 10, x + pitch - 4};
}
constexpr TabLine kLogLine{kBesideLaff, 196};
constexpr TabLine kToonHint{kBesideLaff, 178, kScreenW - 12};
// Tab i of n spans [tabX(i, n), tabX(i + 1, n)).
constexpr float tabX(int i, int n) { return kLaffPocketW + i * (kScreenW - kLaffPocketW) / n; }

// ---- Map tab (render/ui.cpp) and the book's Map page: the teleport row, then Home ----
namespace hoods {
constexpr int kCount = 8; // render/ui.h kNumTeleportHoods
constexpr float kRowY = 148, kRowH = 26, kHoodW = kScreenW / kCount;
// Home and the place label sit under the row: beside the laff pocket on the tab, at the left
// edge on the book page (which has no pocket).
constexpr float kHomeY = 178, kHomeW = 76, kHomeH = 24;
constexpr float kTabHomeX = kLaffPocketW + 2, kBookHomeX = 4;
constexpr int kIdHome = 100; // hoods are 0..kCount-1
} // namespace hoods
// Hood buttons span the whole row so a touch anywhere in a column hits it (as before).
void buildHoodRow(FocusGroup& group, float homeX);

// ---- Toon tab (render/ui.cpp) ----
namespace toon {
constexpr int kNumColors = 27; // render/ui.h kNumToonColors
constexpr int kSwCols = 9;
constexpr float kSwX = 8, kSwY = 44, kSwSize = 30, kSwGap = 4;
constexpr float kTargetX = 8, kTargetY = 8, kTargetStep = 102, kTargetW = 98, kTargetH = 28;
constexpr float kBookX = kLaffPocketW + 6, kBookY = kLaffPocketTop + 4, kBookW = 320 - kLaffPocketW - 12, kBookH = 24;
constexpr int kIdTarget0 = 300; // + 0 body, 1 shirt, 2 shorts; swatches are 0..26
constexpr int kIdBook = 200;
} // namespace toon
// Online the tab shows ToonTasks and only the book button; offline the colour picker.
void buildToonTab(FocusGroup& group, bool online);

// ---- Book tab (render/ui.cpp): one button per Shtiker Book page (ids = Book::PageIndex) ----
namespace booktab {
constexpr int kCount = 10, kCols = 3;
// Four rows stay above the tab bar (y 208) and above the hint at y 180.
constexpr float kX0 = 14, kY0 = 30, kBtnW = 92, kBtnH = 32, kStepX = 100, kStepY = 36;
} // namespace booktab
void buildBookTab(FocusGroup& group);

// ---- Shtiker Book pages (ui/book_pages/*). The page area starts at (2, 24). ----
namespace book {
// Options page: ids 1..11, matching PageOptions::handleInput.
constexpr int kIdStereo = 1;
constexpr int kIdDebugHud = 2;
constexpr int kIdLodBias = 3;
constexpr int kIdMusicMinus = 4;
constexpr int kIdMusicPlus = 5;
constexpr int kIdSfxMinus = 6;
constexpr int kIdSfxPlus = 7;
constexpr int kIdStressMinus = 8;
constexpr int kIdStressPlus = 9;
constexpr int kIdQuit = 10;
constexpr int kIdFrameRate = 11;
constexpr float kFrameRateX = 170, kFrameRateY = 30, kToggleWidth = 135, kOptionHeight = 20;
// Cogs / Disguise department tabs as drawn (ids 0..3 = Bossbot, Lawbot, Cashbot, Sellbot).
constexpr int kDepts = 4;
constexpr float kDeptX = 8, kDeptY = 27, kDeptStep = 77, kDeptW = 73, kDeptH = 19;
// Fish page genus arrows as drawn.
constexpr float kGenusY = 46, kGenusW = 28, kGenusH = 22, kGenusPrevX = 8, kGenusNextX = 284;
constexpr int kIdGenusPrev = 0;
constexpr int kIdGenusNext = 1;
// SOS page "[Page n/2]" label as drawn.
constexpr float kSosPageX = 246, kSosPageY = 25, kSosPageW = 66, kSosPageH = 14;
constexpr int kIdSosPage = 0;
} // namespace book
void buildBookOptions(FocusGroup& group);
void buildBookDepartments(FocusGroup& group);
void buildBookFishArrows(FocusGroup& group);
void buildBookSosPage(FocusGroup& group);

} // namespace tt::ui::pad
