#pragma once

#include "world/hood.h"

namespace tt::world {

struct HoodSky {
    uint32_t hood; // or the exact zone for Cog HQ places
    const char* name;
    uint8_t horizon[3]; // the dome at eye level (Panda render of the sky model, eye height 6)
    bool world;    // a Cog HQ model's own sky box, baked in world space (not camera-centred)
};

// Hood.skyFile per Toon hood (TTHood, DDHood, BRHood, MMHood, DGHood, DLHood, OZHood, GSHood, GZHood).
inline constexpr HoodSky kSkies[] = {
    {1000, "br", {176, 183, 199}, false}, {2000, "tt", {162, 204, 244}, false}, {3000, "br", {176, 183, 199}, false},
    {4000, "mm", {251, 216, 126}, false}, {5000, "tt", {162, 204, 244}, false}, {6000, "tt", {162, 204, 244}, false},
    {8000, "tt", {162, 204, 244}, false}, {9000, "dl", {74, 81, 130}, false},   {17000, "tt", {162, 204, 244}, false},
};
// SellbotHQExterior and FactoryExterior startSky (cog_sky). Every other Cog HQ place shows the sky
// box inside its own model, which the zone bake stashes (coghq_catalog drop) and bake_sky keeps.
inline constexpr HoodSky kCogSkies[] = {
    {11000, "cog", {88, 88, 88}, false},      {11200, "cog", {88, 88, 88}, false},
    {10000, "hq10000", {109, 106, 105}, true}, {10100, "hq10100", {93, 93, 93}, true},
    {11100, "hq11100", {76, 76, 76}, true},    {12000, "hq12000", {5, 4, 4}, true},
    {12100, "hq12100", {28, 25, 25}, true},    {13000, "hq13000", {45, 44, 44}, true},
    {13100, "hq13100", {49, 47, 46}, true},
};

inline const HoodSky* skyFor(uint32_t zoneId) {
    for (const HoodSky& s : kCogSkies)
        if (s.hood == zoneId) return &s;
    const uint32_t hood = hoodOf(zoneId);
    for (const HoodSky& s : kSkies)
        if (s.hood == hood) return &s;
    return nullptr;
}

} // namespace tt::world
