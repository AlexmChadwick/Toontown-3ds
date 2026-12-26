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

constexpr float cameraFar(uint32_t zoneId) {
    // CogHQ.enter (Sellbot) CogHQCameraFar 900; CashbotHQCameraFar 2000; LawbotHQ / BossbotHQ 3000;
    // OZHood (Acorn Acres) and GSHood (Goofy Speedway) SpeedwayCameraFar 8000. Other toon hoods
    // keep DefaultCameraFar 400, which the Old 3DS 440 profile already covers.
    switch (zoneId / 1000) {
    case 6:
    case 8: return 8000.0f;
    case 10: return 3000.0f;
    case 11: return 900.0f;
    case 12: return 2000.0f;
    case 13: return 3000.0f;
    default: return 0.0f;
    }
}

} // namespace tt::world
