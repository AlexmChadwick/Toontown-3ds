// Record the face under each bottom-screen label using the real panel draw and input paths.
#include "ui/battle_panel.h"
#include "ui/book_pages/page_disguise.h"
#include "ui/disguise_tables.h"
#include "ui/inventory_art.h"
#include "ui/pad_tables.h"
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
    x += w / 2;
    y += h / 2;
    for (auto it = faces.rbegin(); it != faces.rend(); ++it) {
        if (x < it->x || x >= it->x + it->w || y < it->y || y >= it->y + it->h) continue;
        assert(it->color == background && ink == foreground);
        double a = luminance(ink), b = luminance(it->color);
        assert((std::max(a, b) + 0.05) / (std::min(a, b) + 0.05) >= 4.5);
        ++matches;
        return;
    }
    assert(false && "missing label face");
}

namespace tt::ui::theme {
void roundRect(float x, float y, float w, float h, float, u32 color, float) {
    faces.push_back({x, y, w, h, color});
}
void button(float x, float y, float w, float h, u32 face, u32, bool, float, float) {
    faces.push_back({x, y, w, h, face});
}
void textCentered(const C2D_Text& t, float x, float y, float scale, u32 color, float, float z) {
    float w;
    C2D_TextGetDimensions(&t, scale, scale, &w, nullptr);
    C2D_DrawText(&t, 0, x - w / 2, y, z, scale, scale, color);
}
void sky(float, float) {}
void paper(float, float, float, float, float, u32, u32, float) {}
void textFit(const C2D_Text&, float, float, float, u32, float, float) {}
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

int main() {
    checkMerits();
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
