#include "ui/speech_wrap.h"
#include <algorithm>

#include <cassert>
#include <cmath>
#include <cstdio>
#include <string>

int main() {
    using namespace tt::ui;
    char text[166];
    auto check = [&](const char* src, const char* expected, int cap = 166, int bytes = 159) {
        memset(text, '#', sizeof text);
        wrapSpeech(src, bytes, text, cap, 4, 3, [](uint32_t c) {
            return c == 'W' || c == 0x1f41b ? 2 : 1;
        });
        assert(!strcmp(text, expected));
        if (cap < 166) assert(text[cap] == '#');
    };
    check("", "");
    check("abcd", "abcd");
    check(" ha   ha  ", "ha\nha");
    check("I WWW", "I\nWW\nW");
    check("I WWWWW", "I\nWW\nWW");
    check("A\nB\nC\nD", "A\nB\nC");
    check("A \n B", "A\nB");
    check("1234567890123", "1234\n5678\n9012");
    check("WWW", "WW\nW");
    check("WWW", "WW", 4);
    check(u8"123é456", u8"123é\n456");
    check(u8"12\U0001f41b3", u8"12\U0001f41b\n3");
    check(u8"123é", "123", 5);
    check(u8"123é", "123", 166, 4);
    check("x\xf0\x80", "x??");
    check("x\x80", "x?");
    // The shipped ImpressBT W advances 21 units in a 31-high cell.
    constexpr float scale = .45f * 30 / 31;
    const std::string wide(60, 'W');
    wrapSpeech(wide.c_str(), 159, text, sizeof text, 160 / scale, 6, [](uint32_t) { return 21; });
    int count = 0, longest = 0, lines = 1, row = 0;
    for (const char* p = text; *p; ++p) {
        if (*p == '\n') {
            ++lines;
            row = 0;
        } else {
            assert(*p == 'W');
            ++count;
            longest = std::max(longest, ++row);
        }
    }
    assert(lines == 4 && count == 60 && longest == 17);
    assert(fitTextScale(.45f, 72, 368) == .45f && fitTextScale(.45f, 0, 368) == .45f);
    for (int room : {368, 370, 386}) {
        const float width = 60 * 21 * scale;
        assert(std::fabs(width * fitTextScale(.45f, width, room) / .45f - room) < .001f);
    }
    printf("60 W glyphs: %.2f px to %d lines at most %.2f px\n", 60 * 21 * scale, lines, longest * 21 * scale);
}
