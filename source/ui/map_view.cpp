#include "ui/map_view.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "quest/quest_text.h"
#include "render/text_cache.h"
#include "render/ui.h"
#include "render/ui_font.h"
#include "ui/map_key.h"
#include "ui/pad_tables.h"
#include "ui/panel_geometry.h"
#include "ui/theme.h"
#include "world/place.h"

namespace tt::ui {

namespace {

const char* const kHoodShort[kNumTeleportHoods] = {"TTC", "DD", "DG", "MM", "BR", "DL", "AA", "GS"};
static_assert(pad::hoods::kCount == kNumTeleportHoods, "one focus item per teleport hood");

C2D_TextBuf gStatic = nullptr, gDynamic = nullptr;
C2D_Text gHome, gHoods[kNumTeleportHoods];
// Legend rows beside the map, in drawing order; "You" is always shown.
struct LegendRow {
    u32 color;
    const char* label;
};
constexpr LegendRow kLegend[] = {{0, "You"},          {kMarkToon, "Toons"},     {kMarkHq, "Toon HQ"},
                                 {kMarkShop, "Shops"}, {kMarkTrolley, "Trolley"}, {kMarkFishing, "Fishing"},
                                 {kMarkTunnel, "Tunnels"}};
constexpr int kLegendRows = sizeof kLegend / sizeof kLegend[0];
C2D_Text gLegend[kLegendRows];
render::TextCache gCache;

void initText() {
    if (gStatic) return;
    gStatic = C2D_TextBufNew(192);
    gDynamic = C2D_TextBufNew(256);
    render::textParse(&gHome, gStatic, "Go Home");
    C2D_TextOptimize(&gHome);
    for (int i = 0; i < kNumTeleportHoods; i++) {
        render::textParse(&gHoods[i], gStatic, kHoodShort[i]);
        C2D_TextOptimize(&gHoods[i]);
    }
    for (int i = 0; i < kLegendRows; i++) {
        render::textParse(&gLegend[i], gStatic, kLegend[i].label);
        C2D_TextOptimize(&gLegend[i]);
    }
}

void drawArrow(float px, float py, float h, float big, bool street = false) {
    const float fx = -sinf(h), fy = -cosf(h); // screen-space forward
    const float sx = -fy, sy = fx, b = big, t = big * 0.54f, w = big * 0.5f, s = big * 0.77f;
    const float tw = w * 0.69f, tt = t * 0.71f;
    // Most street maps have dark navy gutters next to the tunnel entrances.
    // A paper rim separates the pointer from those gutters and from the
    // tunnel's ink outline. Keep the dark rim on grass and on the paper key.
    const u32 rim = street ? theme::kPaper : theme::kInk;
    const u32 base = street ? theme::kRedDark : theme::kRed;
    C2D_DrawTriangle(px + fx * b, py + fy * b, rim, px - fx * t + sx * w, py - fy * t + sy * w, rim,
                     px - fx * t - sx * w, py - fy * t - sy * w, rim, 0.6f);
    C2D_DrawTriangle(px + fx * s, py + fy * s, theme::kRed, px - fx * tt + sx * tw, py - fy * tt + sy * tw,
                     base, px - fx * tt - sx * tw, py - fy * tt - sy * tw, base, 0.6f);
}

// Keep the same eight-pixel footprint on the map and the key. Use only solid
// geometry: citro2d procedural circles can disappear after the world pass.
void drawMark(float x, float y, u32 color) {
    auto box = [=](float dx, float dy, float w, float h, u32 c) {
        C2D_DrawRectSolid(x + dx, y + dy, 0.55f, w, h, c);
    };
    auto tip = [=](float apex, float base, float width, u32 c) {
        C2D_DrawTriangle(x, y + apex, c, x + width, y + base, c, x - width, y + base, c, 0.55f);
    };
    constexpr u32 ink = theme::kInk;
    switch (color) {
    case kMarkFishing: // diamond
        tip(-4, 0, 4, ink);
        tip(4, 0, -4, ink);
        tip(-3, 0, 3, color);
        tip(3, 0, -3, color);
        break;
    case kMarkHq: // peaked roof
        tip(-4, 0, 4, ink);
        box(-3, 0, 6, 4, ink);
        tip(-2.5f, 0, 2.5f, color);
        box(-2, 0, 4, 3, color);
        break;
    case kMarkTunnel: // arch
        box(-4, -2, 8, 6, ink);
        box(-3, -4, 6, 3, ink);
        box(-3, -2, 6, 5, color);
        box(-1, 0, 2, 4, ink);
        break;
    case kMarkTrolley:
        box(-4, -4, 8, 6, ink);
        box(-3, -3, 6, 4, color);
        box(-3, 2, 2, 2, ink);
        box(1, 2, 2, 2, ink);
        break;
    case kMarkToon: // speech bubble
        box(-4, -4, 8, 6, ink);
        box(-3, -3, 6, 4, color);
        tip(4, 1, -2, ink);
        break;
    default:
        box(-4, -4, 8, 8, ink);
        box(-3, -3, 6, 6, color);
        break;
    }
}

void drawKeyPaper(const MapKey& key, int rows) {
    const float x = key.x, y = key.y, w = key.w, h = key.h;
    constexpr u32 shadow = theme::rgb(0xCC, 0xB4, 0x86);
    C2D_DrawRectSolid(x + 1, y + 1, 0.5f, w, h, shadow);
    C2D_DrawRectSolid(x, y, 0.5f, w, h, theme::kPaper);
    if (w < 84) return;
    // Ruled notepaper with a turned-down corner.
    for (int i = 1; i < rows; ++i) {
        C2D_DrawRectSolid(x + 4, y + 4 + i * key.step, 0.5f, w - 8, 1, theme::rgb(0xC6, 0xDF, 0xE3));
    }
    C2D_DrawRectSolid(x + 20, y, 0.5f, 1, h, theme::rgb(0xF2, 0xA3, 0x8A));
    constexpr u32 paper = theme::kPaperShade;
    C2D_DrawTriangle(x + w - 8, y, paper, x + w + 1, y, paper, x + w + 1, y + 9, paper, 0.5f);
    C2D_DrawTriangle(x + w - 8, y, theme::kYellow, x + w, y + 8, theme::kYellowDark,
                     x + w - 8, y + 8, theme::kYellow, 0.5f);
}

} // namespace

void drawMapFrame(const Context& c, const MapSource& map, float fx0, float fy0, float fw, float fh) {
    // Fit the map (baked image rectangle, else zone bounds) inside the frame, preserving
    // aspect. Map +Y is up.
    theme::paper(fx0, fy0, fw, fh, 6.0f, theme::kPaperShade);
    const float areaX = fx0 + 5, areaY = fy0 + 5, areaW = fw - 10, areaH = fh - 10;
    const bool hasMap = map.image && map.w && map.h;
    // Indoors the map can keep showing the exterior and the last doorway.
    // The interior index is the exterior branch plus 500 and the block.
    const auto kind = world::placeKind(hasMap && c.mapOutside && c.currentZone >= 500
                                          ? c.currentZone - 500 : c.currentZone);
    const float minX = hasMap ? map.minX : c.zoneMinX, maxX = hasMap ? map.maxX : c.zoneMaxX;
    const float minY = hasMap ? map.minY : c.zoneMinY, maxY = hasMap ? map.maxY : c.zoneMaxY;
    const float zw = fmaxf(1.0f, maxX - minX), zh = fmaxf(1.0f, maxY - minY);
    const float scale = hasMap ? fminf(areaW / map.w, areaH / map.h) * map.w / zw : fminf(areaW / zw, areaH / zh);
    int rows[kLegendRows], count = 0;
    if (areaW - zw * scale >= 70 && (c.mapOutside || kind != world::PlaceKind::Interior)) {
        if (!c.mapNoArrow) rows[count++] = 0;
        for (int r = 1; r < kLegendRows; ++r) {
            for (int i = 0; i < c.numMarkers; ++i) {
                if (c.markers[i].color != kLegend[r].color) continue;
                rows[count++] = r;
                break;
            }
        }
    }
    const MapKey key(areaX, areaY, areaW, areaH, zw * scale, count);
    const float ox = key.mapX;
    const float oy = areaY + (areaH - zh * scale) * 0.5f;
    auto mx = [&](float x) { return ox + (x - minX) * scale; };
    auto my = [&](float y) { return oy + (maxY - y) * scale; };

    const bool indoors = !hasMap && kind == world::PlaceKind::Interior;
    if (key.w > 0) drawKeyPaper(key, count);
    if (hasMap) {
        // Narrow cream mat around the printed map.
        C2D_DrawRectSolid(ox - 2, oy - 2, 0.5f, zw * scale + 4, zh * scale + 4, theme::kPaperEdge);
        C2D_DrawRectSolid(ox - 1, oy - 1, 0.5f, zw * scale + 2, zh * scale + 2, theme::kPaper);
        C2D_DrawImageAt(*map.image, ox, oy, 0.5f, nullptr, zw * scale / map.w, zh * scale / map.h);
    } else if (indoors) {
        // No baked map indoors (upstream has none either): a plain floor plan of the room,
        // so the markers still read as "who is where" instead of sitting on grass.
        C2D_DrawRectSolid(ox, oy, 0.5f, zw * scale, zh * scale, C2D_Color32(0x8A, 0x63, 0x3E, 0xFF));
        C2D_DrawRectSolid(ox + 2, oy + 2, 0.5f, zw * scale - 4, zh * scale - 4, C2D_Color32(0xB9, 0x8A, 0x5A, 0xFF));
    } else {
        C2D_DrawRectSolid(ox, oy, 0.5f, zw * scale, zh * scale, C2D_Color32(0x4E, 0x9A, 0x3C, 0xFF));
    }
    // ---- qafix: all marker geometry stays inside the map, above Home ----
    const MapRect rect{ox, oy, zw * scale, zh * scale};
    for (int i = 0; i < c.numMarkers; i++) {
        float x = mx(c.markers[i].x), y = my(c.markers[i].y);
        if (rect.marker(&x, &y, 4)) drawMark(x, y, c.markers[i].color);
    }
    // Heading 0 = +Y = up on the map. Positive heading turns left.
    const float h = c.playerHeadingDeg * 3.14159265f / 180.0f;
    float px = mx(c.playerX), py = my(c.playerY);
    if (!c.mapNoArrow && rect.marker(&px, &py, 13)) {
        drawArrow(px, py, h, 13.0f, hasMap && kind == world::PlaceKind::Street);
    }
    if (key.w > 0) {
        initText();
        // Finish the solid shapes before switching to the font texture.
        for (int i = 0; i < count; ++i) {
            const float y = key.y + 4 + (i + 0.5f) * key.step;
            if (!rows[i]) drawArrow(key.iconX, y + 1, 0.0f, 8.0f);
            else drawMark(key.iconX, y, kLegend[rows[i]].color);
        }
        for (int i = 0; i < count; ++i) {
            const int r = rows[i];
            const float y = key.y + 4 + (i + 0.5f) * key.step - 15 * key.scale;
            theme::textFit(gLegend[r], key.textX, y, key.scale, r ? theme::kInk : theme::kRedDark, key.textWidth);
        }
    }
    // ---- end qafix ----
}

namespace {

// What the last drawHoodControls showed, so a press acts on exactly what the player saw.
struct RowState {
    unsigned avail = 0, teleport = ~0u, visited = ~0u, currentHood = 0;
    bool inPlayground = true, homeAvail = false;
};
RowState gRow;
char gNote[64] = "";
u64 gNoteUntil = 0;
C2D_Text gPlayground, gCogHq;

void note(const char* fmt, const char* name) {
    snprintf(gNote, sizeof gNote, fmt, name ? name : "there");
    gNoteUntil = osGetTime() + 2500;
}

} // namespace

void drawHoodControls(const Context& c, float homeX) {
    using namespace pad::hoods;
    initText();
    if (!gPlayground.buf) {
        render::textParse(&gPlayground, gStatic, "Playground");
        C2D_TextOptimize(&gPlayground);
        render::textParse(&gCogHq, gStatic, "Cog HQ"); // TTLocalizer.MapPageBackToCogHQ
        C2D_TextOptimize(&gCogHq);
    }
    const world::PlaceKind kind = world::placeKind(c.currentZone);
    gRow.avail = c.hoodsAvailable;
    gRow.teleport = c.hoodsTeleport;
    gRow.visited = c.hoodsVisited;
    gRow.currentHood = c.currentHood;
    gRow.inPlayground = !c.currentZone || kind == world::PlaceKind::Playground;
    gRow.homeAvail = c.homeAvailable;
    // Left button: back to the playground from a street or building (MapPage's safeZoneButton),
    // else Go Home, greyed when the server runs no estates.
    const bool back = !gRow.inPlayground && c.currentHood;
    const bool homeOn = back || c.homeAvailable;
    const theme::Pill homePill = homeOn ? theme::Pill::Yellow : theme::Pill::Grey;
    theme::destination(homeX, kHomeY, kHomeW, kHomeH - 3, homePill);
    theme::textCentered(!back ? gHome : c.currentHood >= 10000 ? gCogHq : gPlayground, homeX + kHomeW * 0.5f, kHomeY + 2, 0.5f,
                        theme::pillInk(homePill), kHomeW - 12);
    // Where we are (the hood / street / building title upstream shows on arrival), or for a
    // moment why a press did nothing.
    const float labelX = homeX + kHomeW + 6, labelW = pad::kScreenW - 4 - labelX;
    const bool noting = gNote[0] && osGetTime() < gNoteUntil;
    theme::paper(labelX, kHomeY, labelW, kHomeH - 3, 5.0f, noting ? theme::kPaperShade : theme::kPaper);
    const bool indoors = kind == world::PlaceKind::Interior;
    const char* where = quest::placeTitle(static_cast<int32_t>(c.currentZone));
    if (!where) where = indoors ? "Indoors" : "Toontown";
    C2D_Text label;
    gCache.parse(&label, gDynamic, noting ? gNote : where, 256);
    theme::textCentered(label, labelX + labelW * 0.5f, noting ? kHomeY + 4 : kHomeY + 2,
                        noting ? 0.42f : 0.5f, noting ? theme::kRedDark : theme::kInk, labelW - 12);
    // Teleport row (MapPage), Toontown's quit_button pills: only the hood we are in is highlighted
    // (rollover cyan), as MapPage marks just "You are in"; the others are grey, dark ink when we
    // can go there (teleport access or visited), soft ink when not visited yet / not installed.
    for (int i = 0; i < kNumTeleportHoods; i++) {
        const bool here = kTeleportHoods[i] == c.currentHood;
        theme::destination(i * kHoodW + 2, kRowY, kHoodW - 4, kRowH - 2,
                           here ? theme::Pill::Cyan : theme::Pill::Grey);
    }
    // Keep all eight labels on the same font sheet after drawing the faces.
    for (int i = 0; i < kNumTeleportHoods; i++) {
        const bool have = c.hoodsAvailable & (1u << i);
        const bool here = kTeleportHoods[i] == c.currentHood;
        const bool go = have && (c.hoodsTeleport & (1u << i));
        const bool seen = have && (c.hoodsVisited & (1u << i));
        const float x = i * kHoodW + 2;
        theme::textCentered(gHoods[i], x + (kHoodW - 4) * 0.5f, kRowY + 3, 0.48f,
                            here || go || seen ? theme::kInk : theme::kInkSoft, kHoodW - 10);
    }
}

void pressHoodControl(int id, State& s) {
    using namespace pad::hoods;
    if (id == kIdHome) {
        if (!gRow.inPlayground && gRow.currentHood) {
            s.playgroundRequest = true; // MapPage.backToSafeZone: no access check
        } else {
            s.homeRequest = true; // main explains when the server has no estates
        }
        return;
    }
    if (id < 0 || id >= kNumTeleportHoods) return;
    const unsigned bit = 1u << id;
    const char* name = quest::placeTitle(static_cast<int32_t>(kTeleportHoods[id]));
    if (kTeleportHoods[id] == gRow.currentHood && gRow.inPlayground) {
        note("You're already in %s!", name);
    } else if (!(gRow.avail & bit)) {
        note("%s isn't installed.", name);
    } else if (!(gRow.teleport & bit)) {
        // MapPage.__buttonCallback ignores the press; say why. ToonTasks grant teleport access.
        note(gRow.visited & bit ? "Walk to %s for now." : "Find %s on foot first!", name);
    } else {
        s.teleportRequest = kTeleportHoods[id];
        s.teleportFromMap = true;
    }
}

int placeMarkers(bool playground, const char* const* names, const float* xy, int count, MapMarker* out, int max) {
    int n = 0;
    for (int i = 0; i < count && n < max; i++) {
        const char* name = names[i];
        const size_t len = strlen(name);
        const bool origin = len > 7 && !strcmp(name + len - 7, "_origin"); // door / tunnel exit points
        u32 color = 0;
        if (!strncmp(name, "linktunnel_", 11) && !origin) {
            color = kMarkTunnel;
        } else if (!strcmp(name, "trolley_station")) {
            color = kMarkTrolley;
        } else if (!strcmp(name, "fishing_spot_DNARoot")) {
            color = kMarkFishing;
        } else if (strstr(name, ":toon_landmark_") && !origin) {
            // Roots only ("sz19:toon_landmark_TT_gag_shop_DNARoot"); HQs are baked as door or
            // decal nodes only ("tb71:toon_landmark_hqTT_DNARoot/door_0").
            const char* child = strchr(name, '/');
            if (strstr(name, "_hq")) color = kMarkHq; // door / decal nodes; merged below
            else if (playground && !child) color = kMarkShop;
        }
        if (!color) continue;
        const float x = xy[2 * i], y = xy[2 * i + 1];
        bool dup = false; // one marker per dock (four spots each) and per building (HQ: two doors)
        for (int j = 0; j < n && !dup; j++) {
            const float dx = out[j].x - x, dy = out[j].y - y;
            dup = out[j].color == color && dx * dx + dy * dy < 30.0f * 30.0f;
        }
        if (!dup) out[n++] = {x, y, color};
    }
    return n;
}

} // namespace tt::ui
