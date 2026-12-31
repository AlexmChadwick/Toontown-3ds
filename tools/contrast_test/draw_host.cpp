#include "draw_host.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <deque>

ContrastFill gFills[kMaxFills];
ContrastLabel gLabels[kMaxLabels];
int gFillCount = 0;
int gLabelCount = 0;

namespace {
std::deque<C2D_TextBuf_s> gBufs;
}

u64 osGetTime() { return 1000; }

void C3D_SetScissor(GPU_SCISSORMODE, u32, u32, u32, u32) {}

void resetDrawLog() {
    gFillCount = 0;
    gLabelCount = 0;
}

static void addFill(float x, float y, float w, float h, u32 color) {
    if (w <= 0 || h <= 0) return;
    assert(gFillCount < kMaxFills);
    gFills[gFillCount++] = {x, y, x + w, y + h, color};
}

C2D_TextBuf C2D_TextBufNew(size_t) {
    gBufs.push_back({});
    return &gBufs.back();
}

void C2D_TextBufDelete(C2D_TextBuf) {}

void C2D_TextBufClear(C2D_TextBuf buf) {
    if (buf) buf->glyphs = 0;
}

size_t C2D_TextBufGetNumGlyphs(C2D_TextBuf buf) { return buf ? buf->glyphs : 0; }

const char* C2D_TextFontParse(C2D_Text* text, C2D_Font, C2D_TextBuf buf, const char* str) {
    std::snprintf(text->str, sizeof(text->str), "%s", str ? str : "");
    if (buf) buf->glyphs += std::strlen(text->str);
    return str ? str + std::strlen(str) : str;
}

void C2D_TextOptimize(C2D_Text*) {}

void C2D_TextGetDimensions(const C2D_Text* text, float scaleX, float scaleY, float* width, float* height) {
    const float w = float(std::strlen(text->str)) * 8.0f * scaleX;
    const float h = 30.0f * scaleY;
    if (width) *width = w;
    if (height) *height = h;
}

void C2D_DrawText(const C2D_Text* text, u32 flags, float x, float y, float, float scaleX, float scaleY, u32 color,
                  ...) {
    float w = 0, h = 0;
    C2D_TextGetDimensions(text, scaleX, scaleY, &w, &h);
    float left = x;
    if (flags & C2D_AlignCenter) left = x - w * 0.5f;
    else if (flags & C2D_AlignRight) left = x - w;
    assert(gLabelCount < kMaxLabels);
    ContrastLabel& lab = gLabels[gLabelCount++];
    lab.left = left;
    lab.top = y;
    lab.right = left + w;
    lab.bottom = y + h;
    lab.color = color;
    std::snprintf(lab.str, sizeof(lab.str), "%s", text->str);
}

void C2D_DrawRectSolid(float x, float y, float, float w, float h, u32 color) { addFill(x, y, w, h, color); }

void C2D_DrawRectangle(float x, float y, float, float w, float h, u32 c0, u32, u32, u32) {
    addFill(x, y, w, h, c0);
}

void C2D_DrawTriangle(float x0, float y0, u32 c0, float x1, float y1, u32, float x2, float y2, u32, float) {
    const float left = std::min(x0, std::min(x1, x2));
    const float right = std::max(x0, std::max(x1, x2));
    const float top = std::min(y0, std::min(y1, y2));
    const float bottom = std::max(y0, std::max(y1, y2));
    addFill(left, top, right - left, bottom - top, c0);
}

void C2D_Flush() {}

const ContrastLabel* findLabel(const char* str) {
    for (int i = 0; i < gLabelCount; i++)
        if (!std::strcmp(gLabels[i].str, str)) return &gLabels[i];
    return nullptr;
}

u32 backgroundAt(float x, float y) {
    for (int i = gFillCount - 1; i >= 0; i--) {
        const ContrastFill& f = gFills[i];
        if (x >= f.left && x <= f.right && y >= f.top && y <= f.bottom && (f.color >> 24) == 255) return f.color;
    }
    return 0;
}

static double channel(u32 color, int shift) {
    const double c = double((color >> shift) & 255) / 255.0;
    return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}

double contrastRatio(u32 fg, u32 bg) {
    const double lf = 0.2126 * channel(fg, 0) + 0.7152 * channel(fg, 8) + 0.0722 * channel(fg, 16);
    const double lb = 0.2126 * channel(bg, 0) + 0.7152 * channel(bg, 8) + 0.0722 * channel(bg, 16);
    const double hi = std::max(lf, lb), lo = std::min(lf, lb);
    return (hi + 0.05) / (lo + 0.05);
}

void assertPair(const char* name, u32 fg, u32 bg, double minRatio) {
    const double ratio = contrastRatio(fg, bg);
    if (ratio + 1e-9 < minRatio) {
        std::fprintf(stderr, "FAIL %s fg=%08x bg=%08x ratio=%.2f\n", name, fg, bg, ratio);
        assert(false);
    }
    std::printf("  %s fg=%08x bg=%08x ratio=%.2f\n", name, fg, bg, ratio);
    std::fflush(stdout);
}

void assertLabelContrast(const char* str, u32 expectFg, u32 expectBg) {
    const ContrastLabel* lab = findLabel(str);
    if (!lab) {
        std::fprintf(stderr, "FAIL missing label '%s' (%d labels)\n", str, gLabelCount);
        for (int i = 0; i < gLabelCount; i++) std::fprintf(stderr, "  have '%s'\n", gLabels[i].str);
        assert(false);
    }
    const float cx = (lab->left + lab->right) * 0.5f;
    const float cy = (lab->top + lab->bottom) * 0.5f;
    const u32 bg = backgroundAt(cx, cy);
    if (lab->color != expectFg || bg != expectBg) {
        std::fprintf(stderr, "FAIL %s colors fg=%08x (want %08x) bg=%08x (want %08x)\n", str, lab->color, expectFg,
                     bg, expectBg);
        assert(false);
    }
    assertPair(str, lab->color, bg);
}
