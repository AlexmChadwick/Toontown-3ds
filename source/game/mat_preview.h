#pragma once

#include <cstdio>

#include "core/memory.h"
#include "world/asset_loader.h"

namespace tt::game {

// Make-A-Toon's baked order differs from its screen order. Species uses
// the body room, then Body uses the gender room.
inline constexpr const char* kRoomShops[] = {"gender", "body", "color", "clothes", "name"};
inline constexpr int kRoomGender = 0, kRoomBody = 1, kRoomColor = 2, kRoomClothes = 3, kRoomName = 4;

// One upcoming screen on the existing loader. Request complete models:
// the tiny v2 room files reference a much larger shared textures.ttp.
// All adoption happens on the main thread into empty models after FrameBegin.
class MatPreview {
public:
    void connecting() {
        cancel();
        if (admit(384)) picker_ = Loader::requestModel(kPicker);
    }

    void firstRoom(bool needAtlas) {
        cancel();
        if (!admit(1408)) return;
        common_ = Loader::requestModel(kCommon);
        requestShop(kRoomBody);
        if (needAtlas) atlas_ = Loader::requestModel("romfs:/baked/mat_gui.ttm");
    }

    static int following(int current) {
        switch (current) {
        case kRoomBody: return kRoomGender;
        case kRoomGender: return kRoomColor;
        case kRoomColor: return kRoomClothes;
        case kRoomClothes: return kRoomName;
        default: return -1;
        }
    }

    void nextRoom(int current, bool first, int outgoing = -1) {
        cancel();
        const int next = following(current);
        if (next < 0 || next == outgoing) return;
        if (!admit(first ? 1792 : 1280)) return;
        requestShop(next);
        if (first) {
            for (int i = 0; i < 6; ++i) {
                char path[64];
                smokePath(path, i);
                smoke_[i] = Loader::requestModel(path);
            }
        }
    }

    bool loadPicker(render::Model& dst) { return take(picker_, dst) || dst.load(kPicker); }
    bool takeAtlas(render::Model& dst) { return take(atlas_, dst); }
    bool loadCommon(render::Model& dst) { return take(common_, dst) || dst.load(kCommon); }

    bool loadShop(int shop, render::Model& walls, render::Model& props) {
        // A rename or Back can choose a different shop than the forecast.
        if (shop != shop_) cancel();
        char path[64];
        if (!take(walls_, walls)) {
            shopPath(path, shop, "walls");
            if (!walls.load(path)) return false;
        }
        if (take(props_, props)) return true;
        shopPath(path, shop, "props");
        return props.load(path);
    }

    void loadSmoke(int i, render::Model& dst) {
        if (take(smoke_[i], dst)) return;
        char path[64];
        smokePath(path, i);
        dst.load(path);
    }

    void cancel() {
        drop(picker_);
        drop(atlas_);
        drop(common_);
        drop(walls_);
        drop(props_);
        for (auto& t : smoke_) drop(t);
        shop_ = -1;
    }

private:
    using Loader = world::AssetLoader;
    using Ticket = world::LoadTicket;
    static constexpr const char* kPicker = "romfs:/baked/pick_a_toon.ttm";
    static constexpr const char* kCommon = "romfs:/baked/mat_room/mat_room_common.ttm";

    // Linear payloads including mip levels are 289 KiB for the picker,
    // 1271 KiB on entry, 1665 KiB for gender + smoke and <=1148 KiB
    // for any pair. Leave the scene reserve intact on full-heap systems.
    static bool admit(unsigned kib) {
        if (!Loader::available()) return false;
        const auto heaps = mem::heapReport();
        return heaps.heap >= mem::kHeapBudget && heaps.linear >= mem::kLinearBudget &&
               mem::linearFreeBytes() >= (8192u + kib) * 1024;
    }

    static void shopPath(char (&path)[64], int shop, const char* part) {
        std::snprintf(path, sizeof(path), "romfs:/baked/mat_room/mat_room_%s_%s.ttm", kRoomShops[shop], part);
    }
    static void smokePath(char (&path)[64], int i) {
        std::snprintf(path, sizeof(path), "romfs:/baked/mat_room/mat_room_smoke_%d.ttm", i + 1);
    }
    void requestShop(int shop) {
        shop_ = shop;
        char path[64];
        shopPath(path, shop, "walls");
        walls_ = Loader::requestModel(path);
        shopPath(path, shop, "props");
        props_ = Loader::requestModel(path);
    }

    static void drop(Ticket& t) {
        if (t) Loader::cancel(t);
        t = world::kNoTicket;
    }
    static bool take(Ticket& t, render::Model& dst) {
        if (!t) return false;
        const bool ready = Loader::takeModel(t, dst);
        if (!ready) Loader::cancel(t);
        t = world::kNoTicket;
        return ready;
    }

    int shop_ = -1;
    Ticket picker_{}, atlas_{}, common_{}, walls_{}, props_{}, smoke_[6]{};
};

} // namespace tt::game
