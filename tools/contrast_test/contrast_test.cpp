#include "draw_host.h"

#include <cassert>
#include <cstdio>
#include <cstring>

#include "ui/battle_panel.h"
#include "ui/book_pages/page_disguise.h"
#include "ui/disguise_tables.h"
#include "ui/gag_data.h"
#include "ui/theme.h"

#define private public
#include "ui/minigame_purchase_panel.h"
#include "ui/shop_panel.h"
#undef private

namespace {

using tt::ui::theme::kGreen;
using tt::ui::theme::kGrey;
using tt::ui::theme::kInk;
using tt::ui::theme::kInkSoft;
using tt::ui::theme::kPaper;
using tt::ui::theme::kRedDark;
using tt::ui::theme::kWhite;
using tt::ui::theme::shopTrackFill;

void checkOldAndNewRatios() {
    const u32 oldSoft = C2D_Color32(0x7A, 0x66, 0x50, 0xFF);
    const u32 oldRed = tt::ui::theme::kRed;
    std::puts("theme pairs");
    std::printf("  old white on green ratio=%.2f\n", contrastRatio(kWhite, kGreen));
    assertPair("new ink on green", kInk, kGreen);
    std::printf("  old white on red ratio=%.2f\n", contrastRatio(kWhite, oldRed));
    assertPair("new white on redDark", kWhite, kRedDark);
    std::printf("  old inkSoft on grey ratio=%.2f\n", contrastRatio(oldSoft, kGrey));
    assertPair("new inkSoft on grey", kInkSoft, kGrey);
    assertPair("ink on paper", kInk, kPaper);
    assertPair("redDark on paper", kRedDark, kPaper);
    for (int t = 0; t < 7; t++) {
        char name[48];
        std::snprintf(name, sizeof name, "locked track %d ink", t);
        assertPair(name, kInk, shopTrackFill(t, false));
        std::snprintf(name, sizeof name, "unlocked track %d ink", t);
        assertPair(name, kInk, shopTrackFill(t, true));
    }
}

void drawDisguise(int dept, unsigned parts, int level, int merits) {
    tt::ui::PageDisguise page;
    page.init();
    page.setActiveDept(dept);
    tt::net::OwnBookStats book{};
    book.cogParts[dept] = parts;
    book.cogTypes[dept] = 7;
    book.cogLevels[dept] = uint8_t(level - 1);
    book.cogMerits[dept] = uint16_t(merits);
    tt::ui::BookDrawContext ctx;
    ctx.book = &book;
    resetDrawLog();
    page.draw(0, 0, 320, 240, ctx);
    page.shutdown();
}

void testDisguise() {
    std::puts("disguise draw");
    const uint32_t fullSellbot = (1u << tt::ui::kPartsPerSuit[3]) - 1u;
    const uint16_t need = tt::ui::getNeededMerits(3, 7, 48);
    char partial[32], full[32];
    std::snprintf(partial, sizeof partial, "%u of %u", unsigned(need / 2), unsigned(need));
    std::snprintf(full, sizeof full, "%u of %u", unsigned(need), unsigned(need));

    drawDisguise(3, fullSellbot, 49, need / 2);
    assertLabelContrast(partial, kInk, kPaper);
    assertLabelContrast("Sellbot", kInk, tt::ui::theme::rgb(223, 172, 89));
    assertLabelContrast("Bossbot", kInk, tt::ui::theme::rgb(204, 199, 196));
    assertLabelContrast("Lawbot", kInk, tt::ui::theme::rgb(191, 199, 204));
    assertLabelContrast("Cashbot", kInk, tt::ui::theme::rgb(191, 209, 201));

    drawDisguise(3, fullSellbot, 49, need);
    assertLabelContrast(full, kInk, kPaper);
    assert(findLabel("Ready for a promotion!"));
    assertPair("ready banner", tt::ui::theme::kGreenDark, kPaper);

    for (int d = 0; d < 4; d++) {
        const uint16_t n = tt::ui::getNeededMerits(d, 7, 0);
        drawDisguise(d, (1u << tt::ui::kPartsPerSuit[d]) - 1u, 1, n / 2);
        char label[32];
        std::snprintf(label, sizeof label, "%u of %u", unsigned(n / 2), unsigned(n));
        assertLabelContrast(label, kInk, kPaper);
        drawDisguise(d, (1u << tt::ui::kPartsPerSuit[d]) - 1u, 1, n);
        std::snprintf(label, sizeof label, "%u of %u", unsigned(n), unsigned(n));
        assertLabelContrast(label, kInk, kPaper);
    }
}

tt::world::BattleView baseBattle() {
    tt::world::BattleView v;
    v.phase = tt::world::BattlePhase::Input;
    v.numCogs = 1;
    v.cogs[0].doId = 1;
    std::snprintf(v.cogs[0].name, sizeof v.cogs[0].name, "Flunky");
    v.cogs[0].level = 1;
    v.cogs[0].hp = 10;
    v.cogs[0].maxHp = 10;
    v.cogs[0].active = true;
    v.numToons = 1;
    v.toons[0].doId = 2;
    v.toons[0].active = true;
    v.toons[0].local = true;
    v.toons[0].hp = 15;
    v.toons[0].maxHp = 15;
    v.status = "Choose a gag";
    return v;
}

void testBattle() {
    std::puts("battle draw");
    tt::ui::BattlePanel panel;
    assert(panel.init());
    uint8_t count[7][7] = {};
    uint16_t exp[7] = {};
    uint8_t access[7] = {1, 1, 1, 1, 1, 1, 1};
    count[4][0] = 1;
    tt::ui::BattleGags g{count, exp, access};

    auto v = baseBattle();
    v.cogs[0].lured = true;
    resetDrawLog();
    panel.draw(v, g);
    assertLabelContrast("Lured", kInk, kGreen);

    v.phase = tt::world::BattlePhase::Reward;
    v.floorReward = false;
    v.numRewardRows = 7;
    v.cogsDefeated = 1;
    v.rewardSent = false;
    for (int t = 0; t < 7; t++) {
        v.reward[t].track = t;
        v.reward[t].orig = 0;
        v.reward[t].earned = 0;
    }
    resetDrawLog();
    panel.draw(v, g);
    assertLabelContrast("Continue", kInk, kGreen);
    assertLabelContrast("0/20", kInk, kPaper); // toon-up next level is 20

    for (int t = 0; t < 7; t++) {
        v.reward[t].orig = 0;
        v.reward[t].earned = 0;
    }
    v.reward[3].orig = 0;
    v.reward[3].earned = 20; // Sound next after 0 is 40, so 20 is partial
    resetDrawLog();
    panel.draw(v, g);
    assertLabelContrast("20/40", kInk, kPaper);

    v.reward[3].earned = 40;
    resetDrawLog();
    panel.draw(v, g);
    assertLabelContrast("40/200", kInk, kPaper);

    v.rewardSent = true;
    resetDrawLog();
    panel.draw(v, g);
    assertLabelContrast("Continue", kInk, kGrey);

    v = baseBattle();
    v.cogs[0].active = false;
    resetDrawLog();
    panel.draw(v, g);
    assertLabelContrast("Flunky", kInkSoft, kGrey);

    panel.shutdown();
}

void testFireBadge() {
    std::puts("battle fire draw");
    tt::ui::BattlePanel panel;
    assert(panel.init());
    uint8_t count[7][7] = {};
    uint16_t exp[7] = {};
    uint8_t access[7] = {1, 1, 1, 1, 1, 1, 1};
    tt::ui::BattleGags g{count, exp, access};
    auto v = baseBattle();
    v.canFire = true;
    v.pinkSlips = 1;
    panel.handleInput(0, {}, v, g);
    touchPosition fireTap;
    fireTap.px = 10;
    fireTap.py = 210;
    panel.handleInput(KEY_TOUCH, fireTap, v, g);
    resetDrawLog();
    panel.draw(v, g);
    assertLabelContrast("Fire", kWhite, kRedDark);
    panel.shutdown();
}

void fillShopProfile(tt::shop::Profile& p) {
    for (int t = 0; t < 7; t++) {
        p.trackAccess[t] = t >= 4 ? 1 : 0; // throw and squirt unlocked, others locked
        p.experience[t] = 10000;
    }
    p.trackAccess[3] = 1; // Sound unlocked
    p.maxCarry = 20;
}

void testShops() {
    std::puts("shop draw");
    tt::ui::ShopPanel shop;
    assert(shop.init());
    shop.active_ = true;
    shop.dirty_ = true;
    fillShopProfile(shop.profile_);
    shop.cart_.money = 10;
    shop.note_[0] = 0;
    for (int t = 0; t < 7; t++) shop.profile_.trackAccess[t] = 0;
    resetDrawLog();
    shop.draw();
    assertLabelContrast("Toon-Up", kInk, shopTrackFill(0, false));
    assertLabelContrast("Trap", kInk, shopTrackFill(1, false));
    assertLabelContrast("Lure", kInk, shopTrackFill(2, false));
    assertLabelContrast("Sound", kInk, shopTrackFill(3, false));
    assertLabelContrast("Throw", kInk, shopTrackFill(4, false));
    assertLabelContrast("Squirt", kInk, shopTrackFill(5, false));
    assertLabelContrast("Drop", kInk, shopTrackFill(6, false));
    fillShopProfile(shop.profile_);
    shop.dirty_ = true;
    resetDrawLog();
    shop.draw();
    assertLabelContrast("Sound", kInk, shopTrackFill(3, true));
    assertLabelContrast("Throw", kInk, shopTrackFill(4, true));
    assertLabelContrast("Toon-Up", kInk, shopTrackFill(0, false));
    assertLabelContrast("Trap", kInk, shopTrackFill(1, false));
    assertLabelContrast("Lure", kInk, shopTrackFill(2, false));
    assertLabelContrast("Squirt", kInk, shopTrackFill(5, true));
    assertLabelContrast("Drop", kInk, shopTrackFill(6, true));
    std::snprintf(shop.note_, sizeof shop.note_, "Your gag bag is full!");
    shop.dirty_ = true;
    resetDrawLog();
    shop.draw();
    assertLabelContrast("Your gag bag is full!", kRedDark, kPaper);
    shop.shutdown();

    std::puts("minigame purchase draw");
    tt::ui::MinigamePurchasePanel buy;
    assert(buy.init());
    buy.active_ = true;
    buy.dirty_ = true;
    fillShopProfile(buy.profile_);
    buy.cart_.money = 10;
    for (int t = 0; t < 7; t++) buy.profile_.trackAccess[t] = 0;
    resetDrawLog();
    buy.draw();
    assertLabelContrast("Toon-Up", kInk, shopTrackFill(0, false));
    assertLabelContrast("Trap", kInk, shopTrackFill(1, false));
    assertLabelContrast("Lure", kInk, shopTrackFill(2, false));
    assertLabelContrast("Sound", kInk, shopTrackFill(3, false));
    assertLabelContrast("Throw", kInk, shopTrackFill(4, false));
    assertLabelContrast("Squirt", kInk, shopTrackFill(5, false));
    assertLabelContrast("Drop", kInk, shopTrackFill(6, false));
    fillShopProfile(buy.profile_);
    buy.dirty_ = true;
    resetDrawLog();
    buy.draw();
    assertLabelContrast("Sound", kInk, shopTrackFill(3, true));
    assertLabelContrast("Throw", kInk, shopTrackFill(4, true));
    assertLabelContrast("Toon-Up", kInk, shopTrackFill(0, false));
    assertLabelContrast("Trap", kInk, shopTrackFill(1, false));
    assertLabelContrast("Lure", kInk, shopTrackFill(2, false));
    assertLabelContrast("Squirt", kInk, shopTrackFill(5, true));
    assertLabelContrast("Drop", kInk, shopTrackFill(6, true));
    std::snprintf(buy.note_, sizeof buy.note_, "Need more jellybeans.");
    buy.dirty_ = true;
    resetDrawLog();
    buy.draw();
    assertLabelContrast("Need more jellybeans.", kRedDark, kPaper);
    buy.shutdown();
}

} // namespace

int main() {
    checkOldAndNewRatios();
    testDisguise();
    testBattle();
    testFireBadge();
    testShops();
    std::puts("contrast_test: PASS");
    return 0;
}
