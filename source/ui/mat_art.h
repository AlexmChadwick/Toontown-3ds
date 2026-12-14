// Make-A-Toon's button art (tt_m_gui_mat_mainGui): one copy of romfs:/baked/mat_gui.ttm
// (bake_mat_gui.py), read ahead on the shared loader or on first use, released with the front end.
#pragma once

#include "ui/mat_gui_atlas.h"

namespace tt::ui {

// Draws `art` stretched into (x, y, w, h), mirrored left-right when flipX (MakeAToon's back
// button is the next button mirrored). Returns false when the atlas is missing.
bool drawMatArt(MatArt art, float x, float y, float w, float h, float z = 0.5f, bool flipX = false);
// Draws `art` scaled to w x h and turned `degrees` clockwise about its centre (cx, cy), as
// ColorShop's tilted Head / Body / Legs frames. Returns false when the atlas is missing.
bool drawMatArtRotated(MatArt art, float cx, float cy, float w, float h, float degrees, float z = 0.5f);
// The part's width / height, for callers that keep its aspect.
float matArtAspect(MatArt art);
// Reads the atlas on the shared loader ahead of its first draw (Pick-A-Toon with an empty
// square); the first draw takes it. Its main-thread read froze that frame 60 ms in Old Azahar.
void prefetchMatArt();
// Frees the atlas (the front end calls this when it shuts down).
void releaseMatArt();

} // namespace tt::ui
