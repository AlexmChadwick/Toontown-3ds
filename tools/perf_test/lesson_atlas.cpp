// Step the production asset worker manually and read the actual RomFS atlases.
// Only the host GPU, linear heap and file prefix need stand-ins.
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <citro3d.h>
#include "core/load_profile.h"
#include "core/memory.h"
#include "ui/lesson_atlas.h"
#include "ui/tutorial_art.h"
#include "world/asset_loader.cpp"

using namespace tt::ui;
using namespace tt::world;
using SheetId = LessonAtlas;

static unsigned freeBytes = 16u << 20;
static int opens, textures;
static bool rejectRead, tapDuringRead;
static C3D_Tex* tapped;

void tt::crash::installForThisThread() {}
void tt::log::write(const char*, ...) {}
void tt::mem::linearLock() {}
void tt::mem::linearUnlock() {}
unsigned tt::mem::linearFreeBytes() { return freeBytes; }

using s16 = int16_t;
using GPU_TEXCOLOR = int;
using GPU_TEXTURE_WRAP_PARAM = int;
constexpr int GPU_ETC1 = 12, GPU_REPEAT = 2, GPU_LINEAR = 1, GPU_TEX_2D = 0;
struct C3D_TexInitParams { int width, height, maxLevel, format, type; bool onVram; };
bool C3D_TexInitWithParams(C3D_Tex* tex, void*, C3D_TexInitParams p) {
    assert(p.format == 0 && p.maxLevel == 0);
    ++textures;
    tex->size = p.width * p.height * 4;
    tex->maxLevel = 0;
    tex->data = std::malloc(tex->size);
    return tex->data != nullptr;
}
void C3D_TexDelete(C3D_Tex* tex) {
    assert(tex->data && textures > 0);
    --textures;
    std::free(tex->data);
    *tex = {};
}
void C3D_TexFlush(C3D_Tex*) {}
void C3D_TexSetFilter(C3D_Tex*, int, int) {}
void C3D_TexSetFilterMipmap(C3D_Tex*, int) {}
void C3D_TexSetWrap(C3D_Tex*, int, int) {}
void* linearAlloc(size_t bytes) { return std::malloc(bytes); }
void linearFree(void* ptr) { std::free(ptr); }

static FILE* hostOpen(const char* path, const char* mode) {
    assert(!std::strncmp(path, "romfs:/baked/", 13) && !std::strcmp(mode, "rb"));
    ++opens;
    if (rejectRead) return nullptr;
    if (tapDuringRead) {
        tapDuringRead = false;
        tapped = lessonTexture(SheetId::Cards);
        assert(tapped && textures == 1);
    }
    char local[96];
    std::snprintf(local, sizeof(local), "romfs%s", path + 6);
    return std::fopen(local, mode);
}

#define fopen hostOpen
#include "render/model.cpp"
#undef fopen

// Texture bytes must agree even for the two same-size sheets.
static C3D_Tex* check(SheetId id, const char* file) {
    auto* tex = lessonTexture(id);
    assert(tex && tex == lessonTexture(id) && tex->data);
    FILE* f = std::fopen(file, "rb");
    assert(f && std::fseek(f, 44, SEEK_SET) == 0);
    u32 table;
    tt::render::TexEntry entry{};
    assert(std::fread(&table, sizeof(table), 1, f) == 1 && std::fseek(f, table, SEEK_SET) == 0);
    assert(std::fread(&entry, sizeof(entry), 1, f) == 1 && entry.dataSize == tex->size);
    assert(std::fseek(f, entry.dataOffset, SEEK_SET) == 0);
    auto* payload = std::malloc(tex->size);
    assert(payload && std::fread(payload, tex->size, 1, f) == 1);
    assert(!std::memcmp(payload, tex->data, tex->size));
    std::free(payload);
    std::fclose(f);
    return tex;
}

int main() {
    constexpr auto cards = SheetId::Cards;
    constexpr const char* cardFile = "romfs/baked/tutorial_gui.ttm";
    AssetLoader::init();
    assert(!AssetLoader::available());
    preparePurchaseArt();
    prepareTutorialArt(101);
    assert(!step() && !opens);
    check(cards, cardFile);
    releaseTutorialArt();
    assert(opens == 1 && !textures);

    gThread = &opens; // host threadCreate leaves the worker off; drive it via step()
    prepareTutorialArt(999);
    freeBytes = 3u << 20;
    preparePurchaseArt();
    prepareTutorialArt(101);
    prepareTutorialArt(110);
    assert(!step());
    freeBytes = 16u << 20;
    LoadTicket slots[AssetLoader::kSlots];
    for (auto& ticket : slots) {
        ticket = AssetLoader::requestModel("occupied");
        assert(ticket);
    }
    prepareTutorialArt(101);
    preparePurchaseArt();
    check(cards, cardFile); // no free ticket
    releaseTutorialArt();
    for (auto ticket : slots) AssetLoader::cancel(ticket);
    assert(!step() && !textures);

    // The trolley preloads only the 128 KiB jar sheet. Both a dropped
    // connection and returning before first draw must retire the ticket.
    preparePurchaseArt();
    preparePurchaseArt();
    assert(AssetLoader::pending() == 1);
    cancelPurchaseArtPreparation();
    assert(!step() && !textures);
    preparePurchaseArt();
    assert(step() && !step() && textures == 1);
    cancelPurchaseArtPreparation();
    assert(!textures);

    // Cancel both queued and finished jobs without publishing any model.
    prepareTutorialArt(110);
    assert(step() && textures == 1 && AssetLoader::pending() == 2);
    cancelTutorialArtPreparation();
    cancelTutorialArtPreparation();
    assert(!step() && !textures);
    prepareTutorialArt(101);
    check(cards, cardFile); // tap before the worker runs
    assert(!step() && textures == 1);
    releaseTutorialArt();
    prepareTutorialArt(101);
    tapDuringRead = true;
    assert(step() && !step() && !tapDuringRead);
    assert(textures == 1 && check(cards, cardFile) == tapped);
    releaseTutorialArt();

    // A failed speculative read can recover on first draw. A missing
    // required file is tried once until the next lesson.
    prepareTutorialArt(101);
    rejectRead = true;
    assert(step() && !textures);
    rejectRead = false;
    check(cards, cardFile);
    releaseTutorialArt();
    rejectRead = true;
    int before = opens;
    assert(!lessonTexture(cards) && !lessonTexture(cards) && opens == before + 1);
    rejectRead = false;
    releaseTutorialArt();

    before = opens;
    preparePurchaseArt();
    assert(step() && !step() && textures == 1 && opens == before + 1);
    auto* gags = check(SheetId::Gags, "romfs/baked/purchase_gui.ttm");
    cancelPurchaseArtPreparation();
    preparePurchaseArt();
    assert(gags && !step() && textures == 1 && opens == before + 1);
    for (int i = 0; i < 3; ++i) {
        prepareTutorialArt(101);
        prepareTutorialArt(110);
    }
    assert(AssetLoader::pending() == 3 && opens == before + 1);
    while (step()) {}
    assert(textures == 4 && opens == before + 4);
    check(cards, cardFile);
    auto* tabs = check(SheetId::Tabs, "romfs/baked/book_tabs.ttm");
    assert(check(SheetId::Gags, "romfs/baked/purchase_gui.ttm") == gags);
    auto* tasks = check(SheetId::Tasks, "romfs/baked/quest_poster.ttm");
    prepareTutorialArt(110);
    releaseTutorialArt();
    assert(!step() && textures == 3 && opens == before + 4);
    assert(lessonTexture(SheetId::Tabs) == tabs && lessonTexture(SheetId::Gags) == gags &&
           lessonTexture(SheetId::Tasks) == tasks && !lessonTexture(SheetId::Count));
    prepareTutorialArt(101);
    assert(step() && textures == 4);
    cancelTutorialArtPreparation();
    AssetLoader::shutdown();
    assert(textures == 3);
    std::puts("PASS tutorial atlases, 4 exact textures, no first-draw opens after preparation, cancellation and fallback");
}
