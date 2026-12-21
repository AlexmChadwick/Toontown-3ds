#include "ui/lesson_atlas.h"

#include "core/log.h"
#include "core/memory.h"
#include "ui/tutorial_art.h"
#include "world/asset_loader.h"

namespace tt::ui {
namespace {

using world::AssetLoader;

struct Sheet {
    const char* path;
    render::Model model{};
    world::LoadTicket ticket = world::kNoTicket;
    bool tried = false;

    void prepare() {
        if (!tried && !ticket) ticket = AssetLoader::requestModel(path);
    }

    void cancel() {
        if (ticket) AssetLoader::cancel(ticket);
        ticket = world::kNoTicket;
    }
};

Sheet sheets[] = {{"romfs:/baked/tutorial_gui.ttm"}, {"romfs:/baked/book_tabs.ttm"},
                  {"romfs:/baked/purchase_gui.ttm"}, {"romfs:/baked/quest_poster.ttm"}};
static_assert(sizeof(sheets) / sizeof(sheets[0]) == unsigned(LessonAtlas::Count));

} // namespace

void preparePurchaseArt() {
    Sheet& gags = sheets[unsigned(LessonAtlas::Gags)];
    if (gags.tried || gags.ticket || !AssetLoader::available()) return;
    // Keep the same reserve as the lessons. A busy queue or tight budget
    // leaves the normal first-draw path in charge.
    if (mem::linearFreeBytes() >= 4u * 1024 * 1024) gags.prepare();
}

void cancelPurchaseArtPreparation() {
    sheets[unsigned(LessonAtlas::Gags)].cancel();
}

void prepareTutorialArt(uint16_t quest) {
    if ((quest != 101 && quest != 110) || !AssetLoader::available()) return;
    // Once per lesson. Leave the 2 MiB reserve plus room for both 512 KiB
    // groups and an in-flight read overlapping an immediate first draw.
    if (mem::linearFreeBytes() < 4u * 1024 * 1024) return;
    if (quest == 101) {
        sheets[unsigned(LessonAtlas::Cards)].prepare();
    } else {
        sheets[unsigned(LessonAtlas::Tabs)].prepare();
        sheets[unsigned(LessonAtlas::Gags)].prepare();
        sheets[unsigned(LessonAtlas::Tasks)].prepare();
    }
}

C3D_Tex* lessonTexture(LessonAtlas atlas) {
    if (atlas >= LessonAtlas::Count) return nullptr;
    Sheet& sheet = sheets[unsigned(atlas)];
    if (!sheet.tried) {
        sheet.tried = true;
        // The model is still empty. A quick tap may beat the worker. Cancel
        // the unpublished ticket and draw this frame via the original path.
        if (sheet.ticket && AssetLoader::takeModel(sheet.ticket, sheet.model)) {
            sheet.ticket = world::kNoTicket;
        } else {
            sheet.cancel();
            if (!sheet.model.load(sheet.path)) TT_LOG("ui: no %s", sheet.path);
        }
    }
    return sheet.model.loaded() ? sheet.model.texture(0) : nullptr;
}

void cancelTutorialArtPreparation() {
    for (Sheet& sheet : sheets) sheet.cancel();
}

void releaseTutorialArt() {
    cancelTutorialArtPreparation();
    // The other sheets are still used by the book and shops after the lesson.
    Sheet& cards = sheets[unsigned(LessonAtlas::Cards)];
    if (cards.model.loaded()) TT_LOG("ui: tutorial_gui released");
    cards.model.unload();
    cards.tried = false;
}

} // namespace tt::ui
