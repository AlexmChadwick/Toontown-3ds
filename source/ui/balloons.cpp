#include "render/ui_font.h"
#include "ui/balloons.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

#include "core/memory.h"
#include "ui/name_plate.h"
#include "ui/platform_badges_atlas.h"

namespace tt::ui {

namespace {

constexpr float kZ = 0.5f;
constexpr float kNameScale = 0.45f;
constexpr float kTextScale = 0.45f;
constexpr float kNameInset = 5.0f, kNamePad = 3.0f, kNameRadius = 4.0f;
constexpr float kBubblePadX = 7.0f, kBubblePadY = 5.0f, kBubbleRadius = 7.0f;
constexpr float kTailH = 9.0f, kTailHalfW = 5.0f;
constexpr float kScreenPad = 2.0f;
constexpr int kMaxLines = 6;
constexpr float kBadgeGap = 2.0f; // badge to name

// Quarter-circle offsets (cos, sin) for rounded corners, 3 segments.
constexpr int kArcSegs = 3;
const float kArc[kArcSegs + 1][2] = {{1.0f, 0.0f}, {0.866025f, 0.5f}, {0.5f, 0.866025f}, {0.0f, 1.0f}};

u32 withAlpha(u32 abgr, float a) {
    const u32 base = abgr >> 24;
    const u32 na = static_cast<u32>(base * a + 0.5f);
    return (abgr & 0x00FFFFFFu) | (na << 24);
}

// Rounded rectangle from triangles: citro2d circles need the proctex unit, which did not
// render after the 3D pass in Azahar (AGENTS.md Phase 1 follow-ups).
void roundRect(float x, float y, float w, float h, float r, u32 c) {
    if (r * 2 > w) r = w * 0.5f;
    if (r * 2 > h) r = h * 0.5f;
    C2D_DrawRectSolid(x + r, y, kZ, w - 2 * r, h, c);
    C2D_DrawRectSolid(x, y + r, kZ, r, h - 2 * r, c);
    C2D_DrawRectSolid(x + w - r, y + r, kZ, r, h - 2 * r, c);
    const float cx[4] = {x + w - r, x + r, x + r, x + w - r};
    const float cy[4] = {y + r, y + r, y + h - r, y + h - r};
    const float sx[4] = {1, -1, -1, 1};
    const float sy[4] = {-1, -1, 1, 1};
    for (int k = 0; k < 4; k++) {
        for (int i = 0; i < kArcSegs; i++) {
            C2D_DrawTriangle(cx[k], cy[k], c, cx[k] + sx[k] * kArc[i][0] * r, cy[k] + sy[k] * kArc[i][1] * r, c,
                             cx[k] + sx[k] * kArc[i + 1][0] * r, cy[k] + sy[k] * kArc[i + 1][1] * r, c, kZ);
        }
    }
}

float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

} // namespace

bool Balloons::init() {
    if (R_FAILED(fontEnsureMapped())) return false;
    const TGLP_s* g = fontGetGlyphInfo(fontGetSystemFont());
    fontScale_ = g && g->cellHeight ? 30.0f / g->cellHeight : 1.0f;
    buf_ = C2D_TextBufNew(kGlyphCapacity);
    cache_ = static_cast<Entry*>(calloc(kCacheSlots, sizeof(Entry)));
    // Platform badges: 4 KiB of linear memory, once. Without it nametags just have no badge.
    {
        mem::LinearGuard g;
        badgeReady_ = C3D_TexInit(&badgeTex_, kBadgeTexW, kBadgeTexH, GPU_RGBA4);
    }
    if (badgeReady_) {
        memcpy(badgeTex_.data, kBadgeTexels, sizeof(kBadgeTexels));
        C3D_TexFlush(&badgeTex_);
        C3D_TexSetFilter(&badgeTex_, GPU_NEAREST, GPU_NEAREST); // drawn 1:1 at whole pixels
        C3D_TexSetWrap(&badgeTex_, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    }
    {
        mem::LinearGuard g;
        plateReady_ = C3D_TexInit(&plateTex_, plate::kWidth, plate::kHeight, GPU_RGBA4);
    }
    if (plateReady_) {
        static constexpr auto pixels = plate::pixels();
        memcpy(plateTex_.data, pixels.data(), pixels.size() * sizeof(uint16_t));
        C3D_TexFlush(&plateTex_);
        C3D_TexSetFilter(&plateTex_, GPU_LINEAR, GPU_LINEAR);
        C3D_TexSetWrap(&plateTex_, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    }
    return buf_ && cache_;
}

void Balloons::shutdown() {
    if (plateReady_) {
        mem::LinearGuard g;
        C3D_TexDelete(&plateTex_);
        plateReady_ = false;
    }
    if (badgeReady_) {
        mem::LinearGuard g;
        C3D_TexDelete(&badgeTex_);
    }
    badgeReady_ = false;
    if (buf_) C2D_TextBufDelete(buf_);
    buf_ = nullptr;
    free(cache_);
    cache_ = nullptr;
}

void Balloons::begin() { numSpeakers_ = 0; }

void Balloons::addSpeaker(float sx, float sy, const char* name, const char* phrase, float ageSec, float depth,
                          u32 nameColor, bool reversed, u8 badge, bool crowdName) {
    if (full()) return;
    Speaker& s = speakers_[numSpeakers_++];
    s.sx = sx;
    s.sy = sy;
    s.age = ageSec;
    s.depth = depth;
    s.speech = showingSpeech(phrase, ageSec);
    s.text = s.speech ? phrase : (name && name[0] ? name : nullptr);
    s.nameColor = nameColor;
    if (!s.text) s.entry = -1;
    s.reversed = reversed;
    s.crowdName = crowdName;
    s.badge = badge >= 1 && badge <= kBadgeCount ? badge : 0;
}

void Balloons::drawBadge(u8 platform, float x, float y) const {
    Tex3DS_SubTexture sub;
    sub.width = kBadgeCell;
    sub.height = kBadgeCell;
    sub.left = float((platform - 1) * kBadgeCell) / kBadgeTexW;
    sub.right = float(platform * kBadgeCell) / kBadgeTexW;
    sub.top = 1.0f; // first texel row = image top (tex3ds orientation)
    sub.bottom = 0.0f;
    C2D_Image img{const_cast<C3D_Tex*>(&badgeTex_), &sub};
    C2D_DrawImageAt(img, floorf(x + 0.5f), floorf(y + 0.5f), kZ);
}

// Three quads instead of a fan at each corner. The middle slice has
// matching neighbours on both sides, even on subpixel stereo projections.
static void drawPlate(C3D_Tex& tex, float x, float y, float w, float h) {
    static const Tex3DS_SubTexture slices[] = {
        {8, 16, 0.00f, 1, 0.25f, 0}, {16, 16, 0.25f, 1, 0.75f, 0}, {8, 16, 0.75f, 1, 1.00f, 0}};
    const float sy = h / plate::kHeight;
    C2D_DrawImageAt({&tex, &slices[0]}, x, y, kZ, nullptr, 1, sy);
    C2D_DrawImageAt({&tex, &slices[1]}, x + plate::kCap, y, kZ, nullptr, (w - 2 * plate::kCap) / 16, sy);
    C2D_DrawImageAt({&tex, &slices[2]}, x + w - plate::kCap, y, kZ, nullptr, 1, sy);
}

void Balloons::flush() {
    C2D_TextBufClear(buf_);
    for (int i = 0; i < kCacheSlots; i++) cache_[i].used = 0;
}

// Greedy word wrap at kMaxTextW using the system font's advance widths (cheap: no text
// buffer). Runs only on a cache miss.
void Balloons::wrapInto(const char* src, char* dst, int cap) const {
    const float maxW = kMaxTextW / (kTextScale * fontScale_); // in font units
    int n = 0, lastSpace = -1, lines = 1;
    float lineW = 0.0f, sinceSpace = 0.0f;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(src); *p && n < cap - 1;) {
        u32 code = *p;
        int units = 1;
        if (code >= 0xC0) { // minimal UTF-8 decode; invalid bytes count as one glyph
            units = code >= 0xF0 ? 4 : code >= 0xE0 ? 3 : 2;
            code &= (0x3F >> (units - 1));
            for (int k = 1; k < units; k++) {
                if ((p[k] & 0xC0) != 0x80) {
                    units = k;
                    break;
                }
                code = (code << 6) | (p[k] & 0x3F);
            }
        }
        if (n + units >= cap) break;
        if (code == '\n') {
            if (++lines > kMaxLines) break;
            lineW = sinceSpace = 0.0f;
            lastSpace = -1;
            dst[n++] = '\n';
            p++;
            continue;
        }
        const charWidthInfo_s* cw = C2D_FontGetCharWidthInfo(nullptr, C2D_FontGlyphIndexFromCodePoint(nullptr, code));
        const float adv = cw ? cw->charWidth : 0.0f;
        if (code == ' ') {
            lastSpace = n;
            sinceSpace = 0.0f;
        } else {
            sinceSpace += adv;
        }
        lineW += adv;
        for (int k = 0; k < units; k++) dst[n++] = static_cast<char>(p[k]);
        p += units;
        if (lineW > maxW && lastSpace >= 0 && code != ' ') {
            if (++lines > kMaxLines) {
                n = lastSpace;
                break;
            }
            dst[lastSpace] = '\n';
            lineW = sinceSpace;
            lastSpace = -1;
        }
    }
    dst[n] = '\0';
}

int Balloons::resolve(const char* s, bool wrap, int hint) {
    const auto matches = [&](const Entry& e) {
        return e.wrapped == wrap && strncmp(e.str, s, kMaxStr - 1) == 0;
    };
    // Submission order is often stable. A reorder, rename or buffer flush
    // can reuse a slot, so check its live key even on the second pass.
    if (hint >= 0 && hint < kCacheSlots && cache_[hint].used && matches(cache_[hint])) return hint;

    int freeSlot = -1;
    for (int i = 0; i < kCacheSlots; i++) {
        Entry& e = cache_[i];
        if (!e.used) {
            if (freeSlot < 0) freeSlot = i;
            continue;
        }
        if (matches(e)) return i;
    }
    char tmp[kMaxStr + kMaxLines];
    if (wrap) {
        wrapInto(s, tmp, sizeof(tmp));
    } else {
        strncpy(tmp, s, kMaxStr - 1);
        tmp[kMaxStr - 1] = '\0';
    }
    const size_t need = strlen(tmp);
    if (freeSlot < 0 || C2D_TextBufGetNumGlyphs(buf_) + need > static_cast<size_t>(kGlyphCapacity)) return -1;
    Entry& e = cache_[freeSlot];
    strncpy(e.str, s, kMaxStr - 1);
    e.str[kMaxStr - 1] = '\0';
    e.wrapped = wrap;
    e.used = 1;
    tt::render::textParse(&e.text, buf_, tmp);
    C2D_TextOptimize(&e.text);
    const float sc = wrap ? kTextScale : kNameScale;
    C2D_TextGetDimensions(&e.text, sc, sc, &e.w, &e.h);
    return freeSlot;
}

void Balloons::draw(C3D_RenderTarget* top, C3D_RenderTarget* right, const C3D_FVec* eyeRows) {
    if (!buf_ || !cache_) return;

    // A crowded frame can exceed the glyph budget. Flush once and retain
    // the subset that fits. Never draw entries from a cleared text buffer.
    for (int pass = 0; pass < 2; ++pass) {
        bool complete = true;
        for (int i = 0; i < numSpeakers_; ++i) {
            Speaker& s = speakers_[i];
            if (!s.text) continue;
            s.entry = resolve(s.text, s.speech, s.entry);
            if (s.entry < 0) {
                complete = false;
                if (!pass) break;
            }
        }
        if (complete || pass) break;
        flush();
    }

    // Resolve, sort and place once for both eyes. Far to near for drawing.
    Layout layout;
    u8* order = layout.order;
    for (int i = 0; i < numSpeakers_; i++) {
        int j = i;
        while (j > 0 && speakers_[order[j - 1]].depth < speakers_[i].depth) {
            order[j] = order[j - 1];
            j--;
        }
        order[j] = i;
    }

    const bool stereo = right && eyeRows;
    layout.tagCount = 0;
    for (int oi = numSpeakers_ - 1; oi >= 0; --oi) {
        const Speaker& s = speakers_[order[oi]];
        if (s.entry < 0 || s.speech) continue;
        const Entry& e = cache_[s.entry];
        const bool badge = s.badge && badgeReady_;
        const float w = e.w + (badge ? kBadgeCell + kBadgeGap : 0.0f) + 2 * kNameInset;
        const float h = badge && kBadgeCell + 2.0f > e.h + kNamePad ? kBadgeCell + 2.0f : e.h + kNamePad;
        const auto tagX = [&](float shift) {
            return clampf(s.sx + shift - w * 0.5f, kScreenPad, kTopW - kScreenPad - w);
        };
        NameRect box{tagX(stereo ? stereoShift(eyeRows[0], s.depth) : 0.0f),
                     clampf(s.sy - h, kScreenPad, kTopH - kScreenPad - h), w, h,
                     stereo ? tagX(stereoShift(eyeRows[1], s.depth)) : 0.0f};
        if (!placeName(box, layout.tags, layout.tagCount, stereo, kTopW, kScreenPad, s.crowdName)) {
            // Skip the same speaker in both eyes without losing its cached text slot.
            order[oi] = kMaxSpeakers;
            continue;
        }
        layout.tags[layout.tagCount++] = box;
    }

    drawEye(top, layout, stereo ? &eyeRows[0] : nullptr, false);
    if (stereo) drawEye(right, layout, &eyeRows[1], true);
}

void Balloons::drawEye(C3D_RenderTarget* top, const Layout& layout, const C3D_FVec* eyeRow, bool right) {
    int tagCount = layout.tagCount;
    C2D_SceneBegin(top);
    // The world left its depth buffer on this target; overlays must not be depth tested.
    C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);

    const u32 kWhiteA = C2D_Color32(0xFF, 0xFF, 0xFF, 0xA0);
    const u32 kBubble = C2D_Color32(0xFF, 0xFF, 0xFF, 0xF2);
    const u32 kOutline = C2D_Color32(0x50, 0x50, 0x50, 0xC0);
    const u32 kInk = C2D_Color32(0x00, 0x00, 0x00, 0xFF);

    for (int oi = 0; oi < numSpeakers_; oi++) {
        if (layout.order[oi] == kMaxSpeakers) continue;
        const Speaker& s = speakers_[layout.order[oi]];
        if (s.entry < 0) continue;
        const Entry& e = cache_[s.entry];
        if (s.speech) {
            const float headX = s.sx + (eyeRow ? stereoShift(*eyeRow, s.depth) : 0.0f);
            const float a = s.age <= kHoldSec ? 1.0f : clampf(1.0f - (s.age - kHoldSec) / kFadeSec, 0.0f, 1.0f);
            const float bw = e.w + 2 * kBubblePadX, bh = e.h + 2 * kBubblePadY;
            const float tipX = clampf(headX, kScreenPad + kBubbleRadius + kTailHalfW,
                                      kTopW - kScreenPad - kBubbleRadius - kTailHalfW);
            const float tipY = clampf(s.sy, bh + kTailH + kScreenPad, kTopH);
            // Bubble sits up-and-right of the tail like Toontown's balloon (up-and-left when
            // CFReversed mirrors it), clamped on screen.
            const float bx = clampf(tipX - bw * (s.reversed ? 0.65f : 0.35f), kScreenPad, kTopW - kScreenPad - bw);
            const float by = tipY - kTailH - bh;
            const float tailX = clampf(tipX, bx + kBubbleRadius + kTailHalfW, bx + bw - kBubbleRadius - kTailHalfW);
            const u32 ol = withAlpha(kOutline, a), fill = withAlpha(kBubble, a);
            roundRect(bx - 1, by - 1, bw + 2, bh + 2, kBubbleRadius + 1, ol);
            C2D_DrawTriangle(tailX - kTailHalfW - 1.5f, by + bh - 1, ol, tailX + kTailHalfW + 1.5f, by + bh - 1, ol,
                             tipX, tipY + 1.5f, ol, kZ);
            roundRect(bx, by, bw, bh, kBubbleRadius, fill);
            C2D_DrawTriangle(tailX - kTailHalfW, by + bh - 1, fill, tailX + kTailHalfW, by + bh - 1, fill, tipX, tipY,
                             fill, kZ);
            C2D_DrawText(&e.text, C2D_WithColor, bx + kBubblePadX, by + kBubblePadY, kZ, kTextScale, kTextScale,
                         withAlpha(kInk, a));
        } else {
            // Platform badge left of the name, inside the tag (1:1, about the name's cap height).
            const bool badge = s.badge && badgeReady_;
            const float badgeW = badge ? kBadgeCell + kBadgeGap : 0.0f;
            const float textH = e.h + kNamePad;
            const NameRect& box = layout.tags[--tagCount];
            const float bw = box.w, bh = box.h;
            const float bx = right ? box.rightX : box.x;
            const float by = box.y;
            if (plateReady_ && bw > 2 * plate::kCap && bh <= 20.0f) drawPlate(plateTex_, bx, by, bw, bh);
            else roundRect(bx, by, bw, bh, kNameRadius, kWhiteA);
            if (badge) drawBadge(s.badge, bx + kNameInset, by + (bh - kBadgeCell) * 0.5f);
            C2D_DrawText(&e.text, C2D_WithColor, bx + kNameInset + badgeW, by + (bh - textH) * 0.5f + kNamePad * 0.5f,
                         kZ, kNameScale, kNameScale, s.nameColor);
        }
    }

    C2D_Flush();
    C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_ALL); // citro2d's C2D_Prepare default
}

} // namespace tt::ui
