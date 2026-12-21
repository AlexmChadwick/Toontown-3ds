#pragma once

#include <citro3d.h>

namespace tt::ui {

// The four existing UI sheets used during Tutorial Tom and HQ Harry's lessons.
enum class LessonAtlas : u8 { Cards, Tabs, Gags, Tasks, Count };

// Main thread. First use takes prepared art or loads it immediately, including
// regular book and shop draws outside the tutorial.
C3D_Tex* lessonTexture(LessonAtlas atlas);

// Main thread. Share the lesson's jar and sign texture with the trolley.
void preparePurchaseArt();
void cancelPurchaseArtPreparation();

} // namespace tt::ui
