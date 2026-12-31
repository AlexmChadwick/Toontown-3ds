// Record the face under each bottom-screen label using the real panel draw and input paths.
#include "ui/battle_panel.h"
#include "ui/book_pages/page_cogs.h"
#include "ui/book_pages/page_disguise.h"
#include "ui/disguise_tables.h"
#include "ui/inventory_art.h"
#include "ui/gag_data.h"
#include "ui/pad_tables.h"
#include "ui/sos_tables.h"
#include "ui/suit_heads_atlas.h"
#include "ui/tutorial_art.h"
#include <cassert>
#include <cmath>
#include <vector>

using namespace tt;
using namespace tt::ui;

struct Face { float x, y, w, h; u32 color; };
static std::vector<Face> faces;
static std::string expected;
static u32 background, foreground;
static int matches;

static double luminance(u32 c) {
    auto linear = [](u8 v) {
        double s = v / 255.0;
        return s <= 0.04045 ? s / 12.92 : std::pow((s + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * linear(c) + 0.7152 * linear(c >> 8) + 0.0722 * linear(c >> 16);
}

void C2D_DrawText(const C2D_Text* t, int, float x, float y, float, float sx, float sy, u32 ink, float) {
    if (t->str != expected) return;
    float w, h;
    C2D_TextGetDimensions(t, sx, sy, &w, &h);
    assert(x >= 0 && x + w <= 320 && y >= 0 && y + h <= 240);
    y += h / 2;
    // Sample along the whole label: a meter can end under any of its glyphs.
    for (int i = 0; i <= 16; ++i) {
        const float px = x + w * (0.02f + 0.06f * i);
        auto it = faces.rbegin();
        while (it != faces.rend() && (px < it->x || px >= it->x + it->w || y < it->y || y >= it->y + it->h)) ++it;
        assert(it != faces.rend() && "missing label face");
        assert(it->color == background && ink == foreground);
        double a = luminance(ink), b = luminance(it->color);
        assert((std::max(a, b) + 0.05) / (std::min(a, b) + 0.05) >= 4.5);
    }
    ++matches;
}

namespace tt::ui::theme {
void roundRect(float x, float y, float w, float h, float, u32 color, float) {
    faces.push_back({x, y, w, h, color});
}
void button(float x, float y, float w, float h, u32 face, u32, bool, float, float) {
    faces.push_back({x, y, w, h, face});
}
void textCentered(const C2D_Text& t, float x, float y, float scale, u32 color, float maxW, float z) {
    float w;
    C2D_TextGetDimensions(&t, scale, scale, &w, nullptr);
    if (maxW > 0 && w > maxW) {
        scale *= maxW / w;
        w = maxW;
    }
    C2D_DrawText(&t, 0, x - w / 2, y, z, scale, scale, color);
}
void sky(float, float) {}
void paper(float x, float y, float w, float h, float, u32 fill, u32 edge, float) {
    faces.push_back({x, y, w, h, edge});
    faces.push_back({x + 2, y + 2, w - 4, h - 4, fill});
}
void textFit(const C2D_Text& t, float x, float y, float scale, u32 color, float maxW, float z) {
    float w;
    C2D_TextGetDimensions(&t, scale, scale, &w, nullptr);
    if (maxW > 0 && w > maxW) scale *= maxW / w;
    C2D_DrawText(&t, 0, x, y, z, scale, scale, color);
}
u32 shade(u32 c, float) { return c; }
u32 mix(u32 c, u32, float) { return c; }
}

namespace tt::ui {
SuitHeadAtlas& SuitHeadAtlas::instance() { static SuitHeadAtlas atlas; return atlas; }
bool SuitHeadAtlas::init() { return false; }
void SuitHeadAtlas::drawHead(int, int, float, float, float, float) {}
bool invArtReady() { return false; }
void invTintBegin() {}
void invTintEnd() {}
void drawInvArt(InvArt, float, float, float, float, float, u32) {}
void drawInvRow(float, float, float, float, float, float, u32) {}
void drawInvMenu(float, float, float, float, float) {}
void drawOutlinedText(const C2D_Text&, float, float, float, float, u32, u32, u32) {}
float tutorialArrowAlpha(float) { return 0; }
bool drawTutorialArrow(float, float, float, float, float, float) { return false; }
bool drawLaffMeter(const LaffFace&, float, float, float, const C2D_Text*, const C2D_Text*, float) { return false; }
float LaffPulse::update(int) { return 1; }
}
tt::render::Model::~Model() = default;
C2D_Font tt::render::uiFont() { return nullptr; }
bool tt::world::attackAffectsGroup(int, int) { return false; }

static void expect(const std::string& label, u32 ink, u32 face) {
    faces.clear();
    expected = label;
    foreground = ink;
    background = face;
    matches = 0;
}

static void checkMerits() {
    PageDisguise page;
    page.init();
    net::OwnBookStats stats{};
    BookDrawContext context;
    context.book = &stats;
    const char* names[] = {"Stock Options", "Jury Notices", "Cogbucks", "Merits"};
    for (int dept = 0; dept < 4; ++dept) {
        page.setActiveDept(dept);
        stats.cogParts[dept] = (1u << kPartsPerSuit[dept]) - 1;
        const int need = getNeededMerits(dept, 0, 0);
        for (int value : {need / 2, need - 1, need}) {
            stats.cogMerits[dept] = value;
            expect(std::string(names[dept]) + "  " + std::to_string(value) + " of " + std::to_string(need),
                   theme::kInk, theme::kPaper);
            page.draw(0, 0, 320, 240, context);
            assert(matches == 1);
        }
    }
    page.shutdown();
}

// Every department tab on both pages, with each department selected in turn.
template <class Page>
static void checkTabs() {
    constexpr u32 kFace[4] = {theme::rgb(204, 199, 196), theme::rgb(191, 199, 204), theme::rgb(191, 209, 201),
                              theme::rgb(210, 194, 196)};
    constexpr u32 kGold[4] = {theme::rgb(230, 185, 82), theme::rgb(210, 185, 115), theme::rgb(204, 191, 83),
                              theme::rgb(223, 172, 89)};
    const char* names[] = {"Bossbot", "Lawbot", "Cashbot", "Sellbot"};
    Page page;
    page.init();
    net::OwnBookStats stats{};
    BookDrawContext context;
    context.book = &stats;
    for (int active = 0; active < 4; ++active) {
        touchPosition touch{u16(pad::book::kDeptX + active * pad::book::kDeptStep + 5), u16(pad::book::kDeptY + 5)};
        assert(page.handleInput(KEY_TOUCH, touch, context) == KEY_TOUCH);
        for (int d = 0; d < 4; ++d) {
            expect(names[d], theme::kInk, d == active ? kGold[d] : kFace[d]);
            page.draw(0, 0, 320, 240, context);
            assert(matches == 1);
        }
    }
    page.shutdown();
}

static void checkGalleryCounts() {
    PageCogs page;
    page.init();
    net::OwnBookStats stats{};
    BookDrawContext context;
    context.book = &stats;
    const struct { u32 status, face; const char* label; } tiers[] = {
        {net::kCogDefeated, theme::rgb(204, 199, 196), "7 of 30"},
        {net::kCogComplete1, theme::rgb(179, 185, 139), "7 of 45"},
        {net::kCogComplete2, theme::rgb(230, 185, 82), "7 of 45"},
    };
    stats.cogCount[0] = 7;
    for (const auto& tier : tiers) {
        stats.cogStatus[0] = tier.status;
        expect(tier.label, theme::kInk, tier.face);
        page.draw(0, 0, 320, 240, context);
        assert(matches == 1);
    }
    page.shutdown();
}

static void checkLabel(BattlePanel& panel, const world::BattleView& view, const char* label, u32 ink, u32 face) {
    expect(label, ink, face);
    panel.draw(view, {});
    assert(matches == 1);
}

// Departed Cogs and Toons, and SOS cards without calls, are grey.
static void checkGreyCards() {
    BattlePanel panel;
    assert(panel.init());
    world::BattleView view{};
    view.phase = world::BattlePhase::Input;
    view.numCogs = 1;
    view.cogs[0].doId = 1;
    view.cogs[0].level = 3;
    snprintf(view.cogs[0].name, sizeof view.cogs[0].name, "Flunky");
    view.numToons = 1;
    view.toons[0].doId = 2;
    view.toons[0].hp = 5;
    view.toons[0].maxHp = 40;
    view.toons[0].running = true;
    checkLabel(panel, view, "Flunky", theme::kInk, theme::kGrey);
    checkLabel(panel, view, "Level 3", theme::kInk, theme::kGrey);
    checkLabel(panel, view, "5/40", theme::kInk, theme::kGrey);
    view.cogs[0].active = view.toons[0].active = true;
    view.toons[0].running = false;
    checkLabel(panel, view, "Flunky", theme::kInk, theme::kPaper);
    checkLabel(panel, view, "Level 3", theme::kInkSoft, theme::kPaper);
    checkLabel(panel, view, "5/40", theme::kRedDark, theme::kPaper);

    view.canSos = true;
    view.numSosCards = 1;
    panel.handleInput(0, {}, view, {});
    panel.handleInput(KEY_TOUCH, {u16(pad::battle::kSosX + 10), u16(pad::battle::kRow2Y + 8)}, view, {});
    for (int track = 0; track < world::kTrackDrop + 1; ++track) {
        const SosCardDef* card = nullptr;
        for (const SosCardDef& def : kSosCards)
            if (def.track == track) card = &def;
        if (!card) continue;
        view.sosCards[0].npcId = card->npcId;
        const char* header = sosTrackName(card->track, card->level);
        view.sosCards[0].count = 2;
        checkLabel(panel, view, header, theme::kInk, track == world::kTrackSound ? theme::kPaper : theme::kTrackColors[track]);
        checkLabel(panel, view, card->name, theme::kInk, theme::kPaper);
        checkLabel(panel, view, "2 Remaining", theme::kGreenDark, theme::kPaper);
        view.sosCards[0].count = 0;
        checkLabel(panel, view, header, theme::kInk, theme::kGreyDark);
        checkLabel(panel, view, card->name, theme::kInk, theme::kGrey);
        checkLabel(panel, view, "0 Remaining", theme::kInk, theme::kGrey);
    }
    panel.shutdown();
}

// Reward values at an empty, half and nearly full bar, and past the last regular gag.
static void checkRewards() {
    BattlePanel panel;
    assert(panel.init());
    world::BattleView view{};
    view.phase = world::BattlePhase::Reward;
    view.numRewardRows = 1;
    for (int track = 0; track < gags::kTracks; ++track) {
        view.reward[0].track = track;
        const int next = gags::kLevelExp[track][1];
        for (int value : {0, next / 2, next - 1, 9999, 10250}) {
            view.reward[0].orig = value;
            int range = 0;
            for (int l = gags::kLevels - 1; l >= 0 && value < gags::kLevelExp[track][l]; --l) range = gags::kLevelExp[track][l];
            const std::string label = value < 10000 ? std::to_string(value) + "/" + std::to_string(range) : "250 to Go!";
            checkLabel(panel, view, label.c_str(), theme::kInk, theme::kPaper);
        }
        view.reward[0].orig = 0;
        view.reward[0].earned = 5;
        checkLabel(panel, view, "+5", theme::kGreenDark, theme::kPaper);
        view.reward[0].earned = 0;
    }
    checkLabel(panel, view, "Continue", theme::kInk, theme::kGreen);
    view.rewardSent = true;
    checkLabel(panel, view, "Continue", theme::kInk, theme::kGrey);
    panel.shutdown();
}

int main() {
    checkMerits();
    checkTabs<PageDisguise>();
    checkTabs<PageCogs>();
    checkGalleryCounts();
    checkGreyCards();
    checkRewards();
    BattlePanel panel;
    assert(panel.init());
    world::BattleView view{};
    view.phase = world::BattlePhase::Input;
    view.canFire = true;
    view.pinkSlips = 1;
    view.numCogs = 1;
    view.cogs[0].active = view.cogs[0].lured = true;
    view.cogs[0].doId = 1;
    expect("Lured", theme::kInk, theme::kGreen);
    panel.draw(view, {});
    assert(matches == 1);
    panel.handleInput(KEY_TOUCH, {u16(pad::battle::kFireX + 10), u16(pad::battle::kBtnY + 8)}, view, {});
    expect("Fire", theme::kWhite, theme::kRedDark);
    panel.draw(view, {});
    assert(matches == 1);
    view.phase = world::BattlePhase::Reward;
    view.numCogs = 0;
    expect("Continue", theme::kInk, theme::kGreen);
    panel.draw(view, {});
    assert(matches == 1);
    panel.shutdown();
}
