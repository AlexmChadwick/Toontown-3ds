#include "ui/fish_photo.h"

#include "core/log.h"
#include "render/model.h"
#include "ui/fish_photo_atlas.h"
#include "ui/fish_trophy_atlas.h"
#include "world/asset_loader.h"

namespace tt::ui {

namespace {

render::Model gPhotos, gTrophies;
bool gTried = false, gTrophiesTried = false;
bool gUsed = false; // drawn since the last fishPhotosFrame()

constexpr const char* kPhotosPath = "romfs:/baked/fish_photos.ttm";
world::LoadTicket gPhotosTicket = world::kNoTicket; // keepFishPhotos' read on the shared loader

// Installs a finished shared-loader read; true while one is still in flight. The staged model
// waits in its loader slot until a photo is drawn, so the per-frame release below never drops it.
bool pollPhotos() {
    if (gPhotosTicket == world::kNoTicket) return false;
    const world::LoadStatus st = world::AssetLoader::poll(gPhotosTicket);
    if (st == world::LoadStatus::Pending) return true;
    gTried = true;
    if (!(st == world::LoadStatus::Ready && !gPhotos.loaded() && world::AssetLoader::takeModel(gPhotosTicket, gPhotos)))
        TT_LOG("fish photo: read ahead of fish_photos.ttm failed (status %u)", unsigned(st));
    world::AssetLoader::cancel(gPhotosTicket);
    gPhotosTicket = world::kNoTicket;
    return false;
}

C3D_Tex* atlas() {
    gUsed = true;
    if (pollPhotos()) return nullptr; // read ahead by fishing, arriving in a frame or two
    if (!gTried) {
        gTried = true;
        if (!gPhotos.load(kPhotosPath)) TT_LOG("fish photo: no fish_photos.ttm");
    }
    return gPhotos.loaded() ? gPhotos.texture(0) : nullptr;
}

void drawCell(C3D_Tex* tex, float ax, float ay, float aw, float ah, float x, float y, float w, float h, float z,
              float atlasW = kFishPhotoAtlas, float atlasH = kFishPhotoAtlas) {
    const float kx = 1.0f / atlasW, ky = 1.0f / atlasH;
    Tex3DS_SubTexture sub{uint16_t(aw), uint16_t(ah), ax * kx, 1.0f - ay * ky, (ax + aw) * kx, 1.0f - (ay + ah) * ky};
    C2D_Image img{tex, &sub};
    C2D_DrawImageAt(img, x, y, z, nullptr, w / aw, h / ah);
}

} // namespace

bool drawFishPhoto(int genus, float x, float y, float w, float h, float z) {
    C3D_Tex* tex = atlas();
    if (!tex) return false;
    for (const FishPhotoCell& c : kFishPhotoCells) {
        if (c.genus != genus) continue;
        drawCell(tex, c.x, c.y, kFishPhotoW, kFishPhotoH, x, y, w, h, z);
        return true;
    }
    return false;
}

bool drawFishItemArt(int item, float cx, float cy, float pxPerUnit, float z) {
    if (item < 0 || item >= kFishItemCount) return false;
    C3D_Tex* tex = atlas();
    if (!tex) return false;
    const FishItemRect& r = kFishItemRects[item];
    const float w = (r.maxX - r.minX) * pxPerUnit, h = (r.maxZ - r.minZ) * pxPerUnit;
    const float x = cx + r.minX * pxPerUnit, y = cy - r.maxZ * pxPerUnit;
    drawCell(tex, r.x, r.y, r.w, r.h, x, y, w, h, z);
    return true;
}

bool drawFishTrophy(int level, float cx, float baseY, float height, float z) {
    if (level < 0 || level >= kFishTrophyLevels) return false;
    gUsed = true;
    if (!gTrophiesTried) {
        gTrophiesTried = true;
        if (!gTrophies.load("romfs:/baked/fish_trophies.ttm")) TT_LOG("fish photo: no fish_trophies.ttm");
    }
    C3D_Tex* tex = gTrophies.loaded() ? gTrophies.texture(0) : nullptr;
    if (!tex) return false;
    const float w = height * kFishTrophyCellW / kFishTrophyCellH;
    drawCell(tex, kFishTrophyCellX[level], 0.0f, kFishTrophyCellW, kFishTrophyCellH, cx - w * 0.5f,
             baseY - height * kFishTrophyBaseFrac, w, height, z, kFishTrophyAtlasW, kFishTrophyAtlasH);
    return true;
}

void prefetchFishPhotos() {
    if (gPhotos.loaded() || gPhotosTicket != world::kNoTicket) return;
    gPhotosTicket = world::AssetLoader::requestModel(kPhotosPath); // kNoTicket: queue full, next frame
}

void dropFishPhotosAhead() {
    if (gPhotosTicket != world::kNoTicket) world::AssetLoader::cancel(gPhotosTicket);
    gPhotosTicket = world::kNoTicket;
}

void fishPhotosFrame() {
    if (!gUsed) releaseFishPhotos();
    gUsed = false;
}

void releaseFishPhotos() {
    if (gPhotos.loaded()) gPhotos.unload();
    if (gTrophies.loaded()) gTrophies.unload();
    gTried = gTrophiesTried = false;
}

} // namespace tt::ui
