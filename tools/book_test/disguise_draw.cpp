// Exercise the production page. Record the text and coloured interiors it submits.
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "ui/book_pages/page_disguise.h"
#include "ui/suit_heads_atlas.h"
#include "ui/theme.h"

namespace {
struct Draw {
    char lines[20][96] = {};
    int count = 0, pips = 0;
    unsigned filled = 0;
    float track = 0, meter = 0;
    u32 color = 0;

    bool has(const char* text) const {
        for (int i = 0; i < count; ++i)
            if (!std::strcmp(lines[i], text)) return true;
        return false;
    }
    void record(const char* fmt, va_list args) {
        assert(count < 20);
        std::vsnprintf(lines[count++], sizeof(lines[0]), fmt, args);
    }
} draw;
}

namespace tt::ui {
bool PageText::init(size_t) { return true; }
void PageText::shutdown() {}
float PageText::draw(float, float, float, u32, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    ::draw.record(fmt, args);
    va_end(args);
    return 0;
}
float PageText::fit(float, float, float, u32, float, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    ::draw.record(fmt, args);
    va_end(args);
    return 0;
}
float PageText::centered(float, float, float, u32, float, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    ::draw.record(fmt, args);
    va_end(args);
    return 0;
}
SuitHeadAtlas& SuitHeadAtlas::instance() { static SuitHeadAtlas atlas; return atlas; }
bool SuitHeadAtlas::init() { return true; }
void SuitHeadAtlas::drawHead(int, int, float, float, float, float) {}
u32 theme::shade(u32 color, float) { return color; }
void theme::button(float, float, float, float, u32, u32, bool, float, float) {}
void theme::roundRect(float, float, float width, float height, float, u32 color, float) {
    if (height == 10) {
        if (color != kPaperShade) draw.filled |= 1u << draw.pips;
        ++draw.pips;
    } else if (height == 14) {
        if (color == kPaperShade) draw.track = width;
        else {
            draw.meter = width;
            draw.color = color;
        }
    }
}
} // namespace tt::ui

int main() {
    using namespace tt::ui;
    PageDisguise page;
    page.init();
    tt::net::OwnBookStats book{};
    BookDrawContext ctx;
    ctx.book = &book;
    auto show = [&](int dept, unsigned parts, int level, int merits) {
        page.setActiveDept(dept);
        book.cogParts[dept] = parts;
        book.cogTypes[dept] = 7;
        book.cogLevels[dept] = level - 1;
        book.cogMerits[dept] = merits;
        draw = {};
        page.draw(0, 0, 320, 240, ctx);
    };
    show(3, 56411, 49, 2750);
    assert(draw.has("Level 49") && draw.has("Suit parts  10 / 10  Complete!"));
    assert(draw.pips == 10 && draw.filled == 0x3ff);
    assert(draw.has("2750 of 5500") && draw.track > 0 && draw.meter == draw.track / 2);
    assert(draw.color != theme::kGreen && !draw.has("Ready for a promotion!"));
    show(3, 56411, 49, 5500);
    assert(draw.has("Ready for a promotion!") && draw.has("5500 of 5500"));
    assert(draw.track > 0 && draw.track == draw.meter && draw.color == theme::kGreen);
    show(3, 56411, 50, 0);
    assert(draw.has("Level 50") && draw.has("Full") && draw.has("Ready for the boss!"));
    assert(draw.track > 0 && draw.track == draw.meter && draw.color == theme::kGreen);
    show(3, 56411 ^ (1u << 15), 50, 0);
    assert(draw.pips == 10 && draw.filled == 0x1ff && draw.has("Suit parts  9 / 10"));
    assert(draw.has("No Cog suit yet") && draw.has("Win parts in the Sellbot Factory."));
    assert(!draw.track && !draw.meter && !draw.has("Full") && !draw.has("Ready for the boss!"));
    show(1, 130175 ^ (1u << 16), 50, 0);
    assert(draw.pips == 14 && draw.filled == 0x1fff && draw.has("Suit parts  13 / 14"));
    assert(draw.has("Complete ToonTasks for suit parts.") && !draw.track && !draw.meter);
    page.shutdown();
    std::puts("Disguise page text, pips and promotion meter PASS");
}
