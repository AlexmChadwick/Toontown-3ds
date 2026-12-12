#include "render/text_cache.h"
#include "ui/focus.h"
// Bottom-screen battle panel (replaces the tabs while the local toon is in a street battle):
// the cogs with their HP (tap one to target it), the gag grid from our inventory, Pass / Run,
// and the reward screen with Continue. Upstream: TownBattle's attack / target panels.
#pragma once

#include <3ds.h>
#include <citro2d.h>

#include "ui/laff_meter.h"
#include "ui/layer_cache.h"
#include "ui/pad_tables.h"
#include "world/battle.h"

namespace tt::ui {

// Our toon's gags (net::OwnStats), as the panel needs them.
struct BattleGags {
    const uint8_t (*count)[7] = nullptr; // [track][level]
    const uint16_t* exp = nullptr;       // [7]
    const uint8_t* access = nullptr;     // [7]
};

class BattlePanel {
public:
    bool init();
    void shutdown();
    // Returns the buttons consumed (all of them while a battle view is shown).
    u32 handleInput(u32 keysDown, const touchPosition& touch, const world::BattleView& v, const BattleGags& g);
    void draw(const world::BattleView& v, const BattleGags& g);
    // The player's choice, once.
    bool popAction(world::BattleAction& out) {
        if (pending_.kind == world::BattleAction::None) return false;
        out = pending_;
        pending_ = world::BattleAction{};
        return true;
    }

private:
    bool usable(const world::BattleView& v, const BattleGags& g, int track, int level) const;
    uint32_t targetFor(const world::BattleView& v, int track) const;
    void text(float x, float y, float scale, u32 color, const char* fmt, ...) __attribute__((format(printf, 6, 7)));
    void drawToons(const world::BattleView& v, float x0, float w);
    // InventoryNew's battle inventory: BATTLE_Menu, a tinted InventoryRow per track and a gag
    // button (icon, count) per unlocked level.
    void drawGagGrid(const world::BattleView& v, const BattleGags& g);
    // InventoryNew's battle buttons (Fire / Pass / Run / SOS) in its own blue.
    void drawButtons(const world::BattleView& v, const BattleGags& g);
    // The Cog cards and the gag grid with its buttons each go through a LayerCache: drawn
    // directly they were 0.67 and 0.56 ms of every battle frame (Old 3DS Azahar). The keys hold
    // every input those draws read; a change of any field redraws the band.
    struct CogCardKey {
        uint32_t doId;
        uint8_t active, target, label, light; // label: 0 none, 1 Fire, 2 Lured, 3 level
        int16_t head, level;
        float fill; // health fraction
        char name[24];
    };
    struct CogKey {
        int32_t n;
        CogCardKey c[4];
    };
    struct GridKey {
        uint8_t choosing, art, canFire, canRun, canSos, pad0;
        int16_t focused;
        uint8_t owned[7], levels[7];
        uint8_t ok[7][7], count[7][7];
    };
    void makeCogKey(const world::BattleView& v, CogKey* k) const;
    void drawCogCards(const world::BattleView& v, const CogKey& k);
    void makeGridKey(const world::BattleView& v, const BattleGags& g, GridKey* k) const;
    void drawSos(const world::BattleView& v);
    void drawFire(const world::BattleView& v);
    void smallButton(float x, float y, float w, bool enabled, const char* label);
    bool sosCallable(const world::BattleView& v, int card) const;
    bool fireable(const world::BattleView& v, int cog) const;
    void centered(float cx, float y, float scale, u32 color, float maxW, const char* str);

    render::TextCache textCache_;
    C2D_TextBuf buf_ = nullptr;
    int target_ = 0; // index into BattleView::cogs
    // TownBattle's sub-panels while choosing: the attack panel, TownBattleSOSPanel, FireCogPanel.
    enum class Mode : uint8_t { Attack, Sos, Fire } mode_ = Mode::Attack;
    int sosView_ = 0; // which eight Rescued Toons the SOS panel shows
    int returnFocus_ = -1; // the attack panel's focus when SOS / Fire opened
    int wantFocus_ = -1;   // focus to set once the next table is built
    bool padDetail_ = false; // the D-Pad moved the focus this round: the status shows its gag's detail
    // Last health logged per card ("battle: cog <id> hp a/b"), so tests can follow the meter.
    uint32_t loggedCog_[4] = {};
    int loggedHp_[4] = {}, loggedMax_[4] = {};
    world::BattleAction pending_{};
    // Each toon card's laff pulse (LaffMeter.animatedEffect), by the doId it last showed.
    uint32_t pulseId_[world::kBattleToonCards] = {};
    LaffPulse pulse_[world::kBattleToonCards];
    FocusGroup focus_{"battle"};
    LayerCache cogCache_{pad::battle::kCogY - 1, pad::battle::kFrameY};
    LayerCache gridCache_{pad::battle::kFrameY, 240.0f};
    CogKey cogKey_{};
    GridKey gridKey_{};
    bool cogKeyValid_ = false, gridKeyValid_ = false;
};

} // namespace tt::ui
