#include "draw_host.h"

#include "render/ui_font.h"
#include "ui/inventory_art.h"
#include "ui/laff_meter.h"
#include "ui/laff_pulse.h"
#include "ui/purchase_art.h"
#include "ui/suit_heads_atlas.h"
#include "ui/tutorial_art.h"
#include "net/client.h"
#include "world/battle.h"
#include "world/battle_fx.h"

namespace tt::render {
C2D_Font uiFont() { return nullptr; }
C2D_Font signFont() { return nullptr; }
bool loadUiFont() { return true; }
void freeUiFont() {}
} // namespace tt::render

namespace tt::ui {

SuitHeadAtlas& SuitHeadAtlas::instance() {
    static SuitHeadAtlas atlas;
    return atlas;
}
bool SuitHeadAtlas::init() { return true; }
void SuitHeadAtlas::shutdown() {}
void SuitHeadAtlas::drawHead(int, int, float, float, float, float) {}

bool invArtReady() { return false; }
void invTintBegin() {}
void invTintEnd() {}
void drawInvArt(InvArt, float, float, float, float, float, u32) {}
void drawInvRow(float, float, float, float, float, float, u32) {}
void drawInvMenu(float, float, float, float, float) {}
void drawOutlinedText(const C2D_Text& t, float x, float y, float z, float scale, u32 fill, u32, u32 flags) {
    C2D_DrawText(&t, C2D_WithColor | flags, x, y, z, scale, scale, fill);
}

bool drawLaffMeter(const LaffFace&, float, float, float, const C2D_Text*, const C2D_Text*, float) { return true; }
float LaffPulse::update(int hp) { return update(hp, [] { return osGetTime(); }); }

bool drawPurchaseArt(PurchaseArt, float, float, float, float, float) { return false; }
float purchaseArtAspect(PurchaseArt) { return 1.0f; }
void drawBeanJar(const C2D_Text& count, float x, float y, float, float z) {
    C2D_DrawText(&count, C2D_WithColor, x, y, z, 0.45f, 0.45f, theme::kInk);
}
float drawJarIcon(float, float, float, float) { return 0; }
void drawGagShopSign(const C2D_Text& title, float x, float y, float, float, float z) {
    C2D_DrawText(&title, C2D_WithColor, x, y, z, 0.45f, 0.45f, theme::kInk);
}

void prepareTutorialArt(uint16_t) {}
void cancelTutorialArtPreparation() {}
bool drawTutorialCard(TutorialCard, float, float, float, float, float) { return false; }
bool drawTutorialArrow(float, float, float, float, float, float) { return false; }

} // namespace tt::ui

namespace tt::world {
GagAtlas& GagAtlas::instance() {
    static GagAtlas atlas;
    return atlas;
}
bool GagAtlas::init() { return true; }
void GagAtlas::drawIcon(int, int, float, float, float, float, float) {}
bool attackAffectsGroup(int track, int level) { return track == 0 || level >= 6; }
} // namespace tt::world

namespace tt::net {
bool Client::sendClerkSetInventory(uint32_t, const uint8_t (*)[7], int16_t, bool) { return true; }
bool Client::sendPurchaseExit() { return true; }
} // namespace tt::net
