// Exercise the real loader queue and UI atlas, with controllable worker steps
// and tagged models standing in for 3DS texture allocation.
#include "game/mat_preview.h"
#include "world/tutorial_preview.h"
#include "world/asset_loader.cpp"
#include "ui/mat_art.cpp"

#include <cassert>
#include <string>

using namespace tt::game;
using namespace tt::world;
using tt::render::Model;
namespace ui = tt::ui;
namespace mem = tt::mem;

static mem::HeapReport heaps{0, mem::kHeapBudget, mem::kLinearBudget, 0};
static unsigned available = 13266 * 1024; // Old 3DS chooser with TTC resident
mem::HeapReport tt::mem::heapReport() { return heaps; }
unsigned tt::mem::linearFreeBytes() { return available; }
void tt::crash::installForThisThread() {}
void tt::log::write(const char*, ...) {}

static void run(int n) {
    Model::worker = true;
    while (n-- > 0) assert(step());
    Model::worker = false;
}

static void empty() {
    assert(!step());
    for (auto& slot : gSlots) assert(slot.state == SlotState::Free && !slot.model.loaded());
}

static void checkShop(MatPreview& p, int shop, const char* name, int ready) {
    Model walls, props;
    const std::string base = std::string("romfs:/baked/mat_room/mat_room_") + name;
    assert(p.loadShop(shop, walls, props));
    assert(walls.path == base + "_walls.ttm" && walls.staged == (ready > 0));
    assert(props.path == base + "_props.ttm" && props.staged == (ready > 1));
}

static void checkOpening(int ready) {
    MatPreview p;
    p.firstRoom(ui::needsMatArt());
    assert(AssetLoader::pending() == 4);
    run(ready);
    Model atlas, common;
    if (p.takeAtlas(atlas)) {
        assert(atlas.staged);
        ui::adoptMatArt(atlas);
        assert(!atlas.loaded());
    }
    assert(ui::needsMatArt() == (ready < 4));
    assert(p.loadCommon(common) && common.path == "romfs:/baked/mat_room/mat_room_common.ttm");
    assert(common.staged == (ready > 0));
    checkShop(p, kRoomBody, "body", ready - 1);
    const auto before = Model::directLoads;
    assert(ui::drawMatArt(ui::MatArt::RotateUp, 0, 0, 30, 30));
    assert(ui::drawMatArtRotated(ui::MatArt::ShuffleFrame, 0, 0, 30, 30, 5));
    assert(Model::directLoads == before + (ready < 4));
    empty();
    p.firstRoom(ui::needsMatArt()); // reentering after Back
    assert(AssetLoader::pending() == 3 && !p.takeAtlas(atlas));
    p.cancel();
    ui::releaseMatArt();
    empty();
}

static void checkDrop(int ready) {
    MatPreview p;
    p.nextRoom(kRoomBody, true);
    assert(AssetLoader::pending() == 8);
    run(ready);
    checkShop(p, kRoomGender, "gender", ready);
    for (int i = 0; i < 6; ++i) {
        Model smoke;
        p.loadSmoke(i, smoke);
        assert(smoke.path == "romfs:/baked/mat_room/mat_room_smoke_" + std::to_string(i + 1) + ".ttm");
        assert(smoke.staged == (ready > i + 2));
    }
    empty();
    p.nextRoom(kRoomGender, false);
    run(2);
    checkShop(p, kRoomColor, "color", 2);
    p.nextRoom(kRoomColor, false);
    run(2);
    checkShop(p, kRoomClothes, "clothes", 2);
    p.nextRoom(kRoomClothes, false);
    run(2);
    checkShop(p, kRoomName, "name", 2);
    p.nextRoom(kRoomName, false);
    empty();
}

static void checkTutorial() {
    TutorialPreview intro;
    const unsigned saved = available;
    available = (10u << 20) - 1;
    intro.begin(true);
    empty();
    ++available;
    for (bool female : {false, true}) {
        for (int ready = 0; ready <= 7; ++ready) {
            intro.begin(female);
            assert(AssetLoader::pending() == 7);
            run(ready);
            Model model;
            assert(intro.takeModel(female, model) == (ready > 0));
            const std::string base = std::string("sdmc:/3ds/toontown3ds/data/chars/") +
                (female ? "minnie" : "mickey") + "_800";
            if (ready) assert(model.staged && model.path == base + ".ttm");
            for (int i = 0; i < TutorialPreview::kClips; ++i) {
                tt::render::Anim clip;
                const bool took = intro.takeClip(i, clip);
                assert(took == (ready > 1 + i));
                if (took) assert(clip.staged && clip.path == base + "_" + TutorialPreview::kNames[i] + ".tta");
            }
            intro.cancel();
            empty();
        }
        Model dst;
        intro.begin(female);
        run(7);
        assert(!intro.takeModel(!female, dst) && !dst.loaded());
        empty();
        intro.begin(female);
        run(3);
        intro.cancel();
        empty();
    }
    available = saved;
}

int main() {
    MatPreview p;
    Model picker;
    p.connecting();
    assert(!AssetLoader::available() && p.loadPicker(picker) && !picker.staged);
    picker.unload();
    AssetLoader::init();
    checkTutorial();
    --heaps.heap;
    p.firstRoom(true);
    empty();
    ++heaps.heap;
    --heaps.linear;
    p.connecting();
    empty();
    ++heaps.linear;
    available = (8192 + 1792) * 1024 - 1;
    p.nextRoom(kRoomBody, true);
    empty();
    ++available;
    p.nextRoom(kRoomBody, true);
    assert(AssetLoader::pending() == 8);
    p.cancel();
    empty();
    available = 13266 * 1024;
    p.connecting();
    assert(AssetLoader::pending() == 1);
    run(1);
    assert(p.loadPicker(picker) && picker.staged && picker.path == "romfs:/baked/pick_a_toon.ttm");
    empty();
    for (int i = 0; i <= 4; ++i) checkOpening(i);
    available = 11994 * 1024;
    for (int i = 0; i <= 8; ++i) checkDrop(i);

    p.firstRoom(true);
    run(4);
    checkShop(p, kRoomName, "name", 0); // naming an existing Toon
    empty();
    p.nextRoom(kRoomColor, false);
    run(1);
    checkShop(p, kRoomGender, "gender", 0); // Back with the wrong walls ready
    empty();
    p.nextRoom(kRoomBody, false, kRoomGender); // still squishing on screen
    empty();
    p.nextRoom(kRoomBody, false); // reentry after Back, smoke already resident
    assert(AssetLoader::pending() == 2);
    p.cancel();
    empty();

    LoadTicket full[AssetLoader::kSlots];
    for (auto& t : full) assert((t = AssetLoader::requestModel("busy")));
    p.firstRoom(true);
    checkShop(p, kRoomBody, "body", 0);
    AssetLoader::cancel(full[0]);
    p.nextRoom(kRoomGender, false); // only walls fit
    for (auto t : full) AssetLoader::cancel(t);
    run(1);
    checkShop(p, kRoomColor, "color", 1);
    empty();
    Model::failWorker = true;
    p.nextRoom(kRoomGender, false);
    run(2);
    checkShop(p, kRoomColor, "color", 0);
    empty();
    Model::failDirect = true;
    p.firstRoom(true);
    run(4);
    Model walls, props, atlas;
    assert(!p.takeAtlas(atlas) && !p.loadShop(kRoomBody, walls, props));
    assert(!ui::drawMatArt(ui::MatArt::NextUp, 0, 0, 30, 30));
    assert(!ui::needsMatArt());
    ui::releaseMatArt();
    p.cancel();
    empty();
    Model::failWorker = Model::failDirect = false;
    static MatPreview interrupted;
    interrupted.nextRoom(kRoomBody, true);
    run(1);
    Model::inFlight = [] { interrupted.cancel(); };
    run(1); // cancel ready, loading and queued tickets together
    Model::inFlight = nullptr;
    empty();
    interrupted.firstRoom(true);
    run(4);
    interrupted.cancel();
    empty();
    AssetLoader::shutdown();
    std::puts("Make-A-Toon picker, atlas, rooms, smoke and interruption checks passed");
}
