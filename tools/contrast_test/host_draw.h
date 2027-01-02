// A software citro2d for the contrast test. The panels draw with the real RomFS textures and
// fonts into an RGB canvas with citro2d's depth rule, and every label is measured against the
// pixels that are under it at the moment it is drawn.
#pragma once

#include <3ds.h>
#include <citro2d.h>

#include <string>
#include <vector>

namespace host {

struct Label {
    std::string text;
    float x, y;            // as passed to C2D_DrawText
    float left, top, right, bottom; // ink box
    float scale;
    u32 color;
    double ratio;          // the ratio that nine tenths of the pixels under the label reach
    u32 under;             // the pixel at that point
    float visible;         // share of the ink box that passes the depth test
    bool backing = false;  // an outline or shadow pass of a later label
    bool outlined = false; // ratio is against its opaque outline
};

// Where romfs/ is. Call before drawing anything.
void setRoot(const std::string& root);
// Start a picture of w x h over mid grey, which neither white nor ink can pass on.
void begin(int w, int h, u32 clear = 0xFF808080);
// Resolve outlines and return the labels drawn since begin().
const std::vector<Label>& labels();
u32 pixel(int x, int y);
double contrast(u32 a, u32 b);
bool savePpm(const std::string& path);

} // namespace host
