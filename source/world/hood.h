#pragma once

#include "world/tutorial_zones.h"

namespace tt::world {

// Streets share a single set of baked files across visibility cells. Keep
// the actual cell ID for network interests, tunnels and Toon positions.
constexpr uint32_t assetZone(uint32_t zone, bool street) {
    return street ? zone - zone % 100 : zone;
}

// ZoneUtil.getCanonicalHoodId. Zero here means no loaded place, not a tunnel token.
inline uint32_t hoodOf(uint32_t zone) {
    if (TutorialZones::isTutorialPlace(zone)) return kToontownCentral;
    if (zone >= 22000 && zone < kDynamicZonesBegin)
        return zone % 2000 < 1000 ? kToontownCentral : 8000;
    return zone - zone % 1000;
}

} // namespace tt::world
