// Drive the actual panel with host input and capture what it submits before rasterization.
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <vector>

#include "ui/battle_panel.h"
#include "ui/inventory_art.h"
#include "ui/pad_tables.h"
#include "ui/suit_heads_atlas.h"
#include "ui/tutorial_art.h"
#include "world/battle_fx.h"
#include "world/suit_tables.h"

using namespace tt::world;
using namespace tt::ui;
namespace b = tt::ui::pad::battle;

namespace {
struct Rect {
    float x, y, w, h;
    u32 color;
};
struct Icon {
    int track, level;
    float alpha;
};
struct Frame {
    std::vector<std::string> labels;
    std::vector<Rect> rows, buttons, cards, lights;
    std::vector<Icon> icons;
    std::vector<int> heads;
    int arrows = 0;

    bool shows(const char* s) const {
        return std::find(labels.begin(), labels.end(), s) != labels.end();
    }
    u32 button(float x, float y) const {
        for (auto r : buttons)
            if (r.x == x && r.y == y) return r.color;
        assert(false && "missing button");
        return 0;
    }
} frame;
}

void C2D_DrawText(const C2D_Text* t, int, float, float, float, float, float, ...) {
    frame.labels.push_back(t->value);
}
namespace tt::render {
C2D_Font uiFont() { return nullptr; }
}
namespace tt::world {
GagAtlas& GagAtlas::instance() {
    static GagAtlas atlas;
    return atlas;
}
void GagAtlas::drawIcon(int t, int l, float, float, float, float, float alpha) {
    frame.icons.push_back({t, l, alpha});
}
}
namespace tt::ui {
SuitHeadAtlas& SuitHeadAtlas::instance() {
    static SuitHeadAtlas atlas;
    return atlas;
}
bool SuitHeadAtlas::init() { return true; }
void SuitHeadAtlas::drawHead(int dept, int type, float, float, float, float) {
    frame.heads.push_back(dept * 8 + type);
}
bool invArtReady() { return true; }
void invTintBegin() {}
void invTintEnd() {}
void drawInvMenu(float, float, float, float, float) {}
void drawInvRow(float x, float y, float w, float h, float, float, u32 tint) {
    frame.rows.push_back({x, y, w, h, tint});
}
void drawInvArt(InvArt art, float x, float y, float w, float h, float, u32 tint) {
    if (art != InvArt::ToonStatus) frame.buttons.push_back({x, y, w, h, tint});
}
void drawOutlinedText(const C2D_Text& t, float, float, float, float, u32, u32, u32) {
    frame.labels.push_back(t.value);
}
bool drawTutorialArrow(float, float, float, float, float, float) {
    ++frame.arrows;
    return true;
}
float LaffPulse::update(int hp) {
    lastHp_ = hp;
    startMs_ = osGetTime();
    return change_;
}
bool drawLaffMeter(const LaffFace&, float, float, float, const C2D_Text*, const C2D_Text*, float) {
    return true;
}
namespace theme {
void sky(float, float) {}
u32 mix(u32 a, u32, float) { return a; }
u32 shade(u32 a, float) { return a; }
void button(float, float, float, float, u32, u32, bool, float, float) {}
void paper(float x, float y, float w, float h, float, u32, u32 edge, float) {
    if (y == b::kCogY) frame.cards.push_back({x, y, w, h, edge});
}
void roundRect(float x, float y, float w, float h, float, u32 color, float) {
    if (w == 9 && h == 9 && y == b::kCogY + 21) frame.lights.push_back({x, y, w, h, color});
}
void textCentered(const C2D_Text& t, float, float, float, u32, float, float) {
    frame.labels.push_back(t.value);
}
void textFit(const C2D_Text& t, float, float, float, u32, float, float) {
    frame.labels.push_back(t.value);
}
}
}

namespace {
struct Fixture {
    BattlePanel panel;
    BattleView view{};
    uint8_t count[7][7]{};
    uint16_t exp[7]{};
    uint8_t access[7]{};
    BattleGags gags{count, exp, access};

    Fixture() {
        assert(panel.init());
        view.phase = BattlePhase::Input;
        view.numCogs = 1;
        view.cogs[0] = {101, "Money Bags", 6, 56, 56, true, false, false, "mb", false};
        view.numToons = 1;
        view.toons[0].active = view.toons[0].local = true;
        view.toons[0].doId = 99;
        access[4] = access[5] = count[4][0] = count[5][0] = 1;
    }
    ~Fixture() { panel.shutdown(); }

    void input(u32 keys = 0, BattleAction::Kind kind = BattleAction::None, uint32_t target = 0,
               int track = 0, int level = 0, touchPosition touch = {}) {
        assert(panel.handleInput(keys, touch, view, gags) == 0xffffffffu);
        BattleAction a;
        assert(panel.popAction(a) == (kind != BattleAction::None));
        assert(a.kind == kind && a.target == target && a.track == track && a.level == level);
        assert(!panel.popAction(a));
    }
    void tap(float x, float y, BattleAction::Kind kind = BattleAction::None, uint32_t target = 0,
             int track = 0, int level = 0) {
        input(KEY_TOUCH, kind, target, track, level, {uint16_t(x), uint16_t(y)});
    }
    void draw() {
        frame = {};
        panel.draw(view, gags);
    }
};

void testInventory() {
    Fixture f;
    f.exp[4] = 10;
    f.count[4][2] = 1; // still locked
    f.count[6][0] = 1; // no track access
    f.input();
    f.draw();
    assert(frame.rows.size() == 7 && frame.icons.size() == 3);
    const char* names[] = {"TOON-UP", "TRAP", "LURE", "SOUND", "THROW", "SQUIRT", "DROP"};
    for (int t = 0; t < 7; ++t) {
        assert(frame.shows(names[t]));
        assert(frame.rows[t].color == theme::kTrackColors[t]);
        assert(frame.rows[t].h == (t == 4 || t == 5 ? 30 : 11));
    }
    assert(frame.icons[0].track == 4 && frame.icons[0].level == 0 && frame.icons[0].alpha == 1);
    assert(frame.icons[1].level == 1 && frame.icons[1].alpha == 0.3f);
    assert(frame.icons[2].track == 5 && frame.icons[2].alpha == 1);
    const float y = frame.rows[4].y + 5;
    f.tap(80, y, BattleAction::Attack, 101, 4);
    f.tap(115, y);
    f.tap(150, y);
    f.tap(80, frame.rows[6].y + 5);
    f.count[4][1] = 2;
    f.input(KEY_DRIGHT);
    f.draw();
    assert(frame.shows("Fruit Pie Slice 2/5  Accuracy: Medium  Damage: 8  One Cog"));
    f.input(KEY_A, BattleAction::Attack, 101, 4, 1);
    f.tap(115, y, BattleAction::Attack, 101, 4, 1);
}

void testCogCard() {
    Fixture f;
    auto& cog = f.view.cogs[0];
    f.input();
    f.draw();
    assert(frame.cards.size() == 1 && frame.cards[0].color == theme::kRed);
    assert(frame.shows("Money Bags") && frame.shows("Level 6"));
    assert(frame.heads.size() == 1 && frame.heads[0] == 21);
    for (int i = 0; i < kNumSuitTypes; ++i) {
        const auto& suit = kSuitTypes[i];
        std::snprintf(cog.name, sizeof cog.name, "%s", suit.name);
        std::snprintf(cog.code, sizeof cog.code, "%s", suit.code);
        cog.level = suit.baseLevel + 1;
        cog.hp = cog.maxHp = suit.hp[0];
        f.draw();
        assert(frame.shows(suit.name));
        assert(frame.heads.size() == 1 && frame.heads[0] == i);
    }
    cog.lured = true;
    cog.skelecog = true;
    f.draw();
    assert(frame.heads.empty() && frame.shows("Lured") && !frame.shows("Level 8"));
    cog.skelecog = false;
    cog.code[0] = 0;
    f.draw();
    assert(frame.heads.empty());

    constexpr u32 green = theme::rgb(0, 255, 0), yellow = theme::rgb(255, 255, 0);
    constexpr u32 orange = theme::rgb(255, 128, 0), red = theme::rgb(255, 0, 0);
    constexpr u32 grey = theme::rgb(76, 76, 76);
    auto light = [&](int hp, int maxHp, u64 ms, u32 expected) {
        cog.hp = hp;
        cog.maxHp = maxHp;
        clockMs = ms;
        f.draw();
        assert(frame.lights.size() == 1 && frame.lights[0].color == expected);
    };
    light(0, 0, 0, green);
    light(96, 100, 0, green);
    light(95, 100, 0, yellow);
    light(70, 100, 0, orange);
    light(30, 100, 0, red);
    light(5, 100, 749, red);
    light(5, 100, 750, grey);
    light(5, 100, 850, red);
    light(0, 100, 250, grey);
    light(0, 100, 350, red);
    clockMs = 0;
}

void testTargets() {
    Fixture f;
    f.view.numCogs = 4;
    for (int i = 1; i < 4; ++i) {
        f.view.cogs[i] = f.view.cogs[0];
        f.view.cogs[i].doId += i;
    }
    f.view.cogs[1].active = false;
    f.input(KEY_R);
    f.input(KEY_A, BattleAction::Attack, 103, 4);
    f.input(KEY_L);
    f.input(KEY_L);
    f.input(KEY_A, BattleAction::Attack, 104, 4);
    f.input(KEY_R);
    f.input(KEY_A, BattleAction::Attack, 101, 4);
    f.draw();
    assert(frame.cards.size() == 4);
    const auto& card = frame.cards[2];
    f.tap(card.x + card.w / 2, card.y + card.h / 2);
    f.tap(frame.cards[1].x + 5, b::kCogY + 5);
    f.draw();
    assert(frame.cards[2].color == theme::kRed && frame.cards[0].color != theme::kRed);
    const float y = frame.rows[4].y + 5;
    f.tap(80, y, BattleAction::Attack, 103, 4);
    f.view.cogs[2].active = false;
    f.draw();
    assert(frame.cards[0].color == theme::kRed && frame.cards[2].color != theme::kRed);
    f.tap(80, y, BattleAction::Attack, 101, 4);
    f.view.cogs[0].active = f.view.cogs[3].active = false;
    f.tap(80, y);
    f.draw();
    for (auto card : frame.cards) assert(card.color != theme::kRed);
}

void testTrackRules() {
    Fixture f;
    for (int i = 0; i < 4; ++i) f.access[i] = f.count[i][0] = 1;
    f.draw();
    auto pick = [&](int track, BattleAction::Kind kind, uint32_t target = 0) {
        f.tap(80, frame.rows[track].y + 5, kind, target, kind == BattleAction::Attack ? track : 0);
    };
    pick(0, BattleAction::None);
    f.view.numToons = 2;
    f.view.toons[1].doId = 42;
    f.view.toons[1].active = true;
    pick(0, BattleAction::Attack, 42);
    pick(3, BattleAction::Attack);
    pick(1, BattleAction::Attack, 101);
    f.view.cogs[0].trapped = true;
    pick(1, BattleAction::None);
    pick(2, BattleAction::Attack, 101);
    f.view.cogs[0].lured = true;
    pick(2, BattleAction::None);
}

void testButtons() {
    Fixture f;
    f.input();
    f.draw();
    assert(frame.shows("PASS") && frame.shows("RUN") && frame.shows("SOS") && frame.shows("FIRE"));
    assert(frame.button(b::kPassX, b::kBtnY) == kInvPressable);
    assert(frame.button(b::kRunX, b::kRow2Y) == kInvDisabledButton);
    assert(frame.button(b::kSosX, b::kRow2Y) == kInvDisabledButton);
    f.tap(25, 230);
    f.tap(85, 230);
    f.tap(85, 210, BattleAction::Pass);
    f.view.canRun = f.view.canSos = true;
    f.draw();
    assert(frame.button(b::kRunX, b::kRow2Y) == kInvPressable);
    assert(frame.button(b::kSosX, b::kRow2Y) == kInvPressable);
    f.tap(25, 230, BattleAction::Run);
    for (auto phase : {BattlePhase::Chosen, BattlePhase::Movie}) {
        f.view.phase = phase;
        f.input(KEY_A);
        f.tap(85, 210);
        f.tap(25, 230);
        f.tap(85, 230);
        f.draw();
        assert(frame.button(b::kPassX, b::kBtnY) == kInvDisabledButton);
        assert(frame.button(b::kRunX, b::kRow2Y) == kInvDisabledButton);
        assert(frame.button(b::kSosX, b::kRow2Y) == kInvDisabledButton);
        assert(frame.cards[0].color != theme::kRed);
        for (auto icon : frame.icons) assert(icon.alpha == 0.3f);
    }
    f.view.phase = BattlePhase::Input;
    f.view.canRun = f.view.canSos = false;
    f.view.tutorialArrows = true;
    f.tap(85, 210);
    f.draw();
    assert(frame.arrows == 2 && !frame.shows("PASS") && !frame.shows("RUN") && !frame.shows("SOS"));
    f.input(KEY_A, BattleAction::Attack, 101, 4);
    f.view.tutorialArrows = false;
    f.count[4][0] = f.count[5][0] = 0;
    f.input(KEY_A, BattleAction::Pass);
    f.view.phase = BattlePhase::Reward;
    f.input(KEY_START, BattleAction::Continue);
}

void testSos() {
    Fixture f;
    f.view.canSos = true;
    f.tap(85, 230);
    f.draw();
    assert(frame.shows("No friends to call!") && frame.shows("BACK") && frame.rows.empty());
    f.input(KEY_B);
    f.input(KEY_A, BattleAction::Attack, 101, 4);
    f.view.numSosCards = 9;
    f.view.sosCards[0] = {1116, 0};
    f.view.sosCards[1] = {65535, 1};
    f.view.sosCards[2] = {1001, 1};
    f.view.sosCards[3] = {1323, 1};
    f.view.sosCards[8] = {2001, 2};
    f.view.cogs[0].lured = true;
    f.tap(85, 230);
    f.draw();
    assert(frame.shows("Page 1 / 2") && frame.shows("Barnacle Bessie") && !frame.shows("Flippy"));
    // Empty, unknown, Trap and Lure cards cannot be called here.
    for (int i = 0; i < 4; ++i) f.tap(35 + i * 80, 80);
    f.input(KEY_R);
    f.draw();
    assert(frame.shows("Page 2 / 2") && frame.shows("Flippy") && frame.shows("2 Remaining"));
    f.tap(35, 80, BattleAction::NpcSos, 2001);
    f.tap(85, 230);
    f.view.cogs[0].lured = false;
    f.input(KEY_A, BattleAction::NpcSos, 1001);
    f.tap(85, 230);
    f.view.canSos = false;
    f.tap(35, 80);
    f.draw();
    assert(frame.rows.size() == 7 && !frame.shows("BACK"));
}

void testFire() {
    Fixture f;
    f.tap(25, 210);
    f.draw();
    assert(frame.button(b::kFireX, b::kBtnY) == kInvDisabledButton);
    f.view.canFire = true;
    f.view.pinkSlips = 1;
    f.tap(25, 210);
    f.draw();
    assert(frame.shows("Fire which Cog?") && frame.shows("PINK SLIPS LEFT: 1"));
    f.input(KEY_A, BattleAction::Fire, 101);
}
} // namespace

int main() {
    testInventory();
    testCogCard();
    testTargets();
    testTrackRules();
    testButtons();
    testSos();
    testFire();
    std::puts("battle_panel_test: passed");
}
