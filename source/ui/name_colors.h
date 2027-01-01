// Nametag text colors, shared by the renderer and the host contrast test.
// ABGR constants (alpha in the top byte), as citro2d expects.
#pragma once

#include <cstdint>

namespace tt::ui {

// Approximation of libotp's CCNormal nametag (the C++ nametag code is not in ref/).
constexpr uint32_t kNameColorToon = 0xFFC04020; // ABGR: RGB(0x20,0x40,0xC0)
// NametagGlobals CCNonPlayer name fg, inactive state (0.6, 0.4, 0.2) darkened to
// #6A4018 so the tag keeps at least 4.5:1 contrast over the 13/15-alpha plate
// (name_plate.h) on any scene, including the darkest plate row over black.
// NPC Toons are never pickable (DistributedNPCToonBase setPickable(0)), so libotp
// draws their names inactive.
constexpr uint32_t kNameColorNpc = 0xFF18406A; // ABGR: RGB(0x6A,0x40,0x18)

} // namespace tt::ui
