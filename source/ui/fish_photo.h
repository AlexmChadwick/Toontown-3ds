// FishPhoto's pictures of the fish genera and the other catches (jellybean jar, old boot, quest
// package): romfs:/baked/fish_photos.ttm from tools/pipeline/bake_fish_photos.py, loaded on the
// first draw (512 KB of linear memory) and released by fishPhotosFrame() once a whole frame has
// passed without one (the catch panel and the book's fish album share it).
#pragma once

#include <citro2d.h>

namespace tt::ui {

// The genus picture over whatever the caller filled (FishPanel's swim colour), stretched over
// the rectangle like the square lens over the display region. False when it cannot be drawn.
bool drawFishPhoto(int genus, float x, float y, float w, float h, float z);
// An item picture (FishItemArt) centred on (cx, cy), at `pxPerUnit` pixels per itemFrame unit.
bool drawFishItemArt(int item, float cx, float cy, float pxPerUnit, float z);
// FishingTrophy at a level (0..6) standing on (cx, baseY), `height` px for the whole cell
// (romfs:/baked/fish_trophies.ttm, bake_fish_trophies.py). Shares the photos' lifetime.
bool drawFishTrophy(int level, float cx, float baseY, float height, float z);
// A catch panel may soon open (a cast is out): reads the photos ahead on the shared loader
// (a 512 KB RomFS read at the catch was a 73 to 93 ms frame). The first photo drawn takes them;
// dropFishPhotosAhead discards a read nobody drew (the Toon left the spot).
void prefetchFishPhotos();
void dropFishPhotosAhead();
// Once per frame, after C3D_FrameBegin (the GPU is done with the previous frame).
void fishPhotosFrame();
void releaseFishPhotos();

} // namespace tt::ui
