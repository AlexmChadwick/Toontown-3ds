#include "ui/tabs.h"

#include <cassert>
#include <cstdio>
#include <initializer_list>

using namespace tt::ui;

int main() {
    // Expected tab order and touch centers on the 320x240 bottom screen.
    constexpr int order[] = {kTabMap, kTabChat, kTabToon, kTabGags, kTabBook, kTabDebug};
    constexpr uint16_t playerCenters[] = {84, 136, 188, 240, 292};
    constexpr uint16_t debugCenters[] = {80, 124, 168, 212, 256, 300};
    for (bool debug : {false, true}) {
        const int count = debug ? 6 : 5;
        const uint16_t* centers = debug ? debugCenters : playerCenters;
        for (int i = 0; i < count; ++i) {
            assert(switchTab(order[i], debug, true, true, KEY_DRIGHT, {}) == order[(i + 1) % count]);
            assert(switchTab(order[i], debug, true, true, KEY_DLEFT, {}) == order[(i + count - 1) % count]);
            assert(switchTab(kTabMap, debug, true, true, KEY_TOUCH, {centers[i], 208}) == order[i]);
            assert(switchTab(kTabMap, debug, true, true, KEY_TOUCH, {centers[i], 207}) == kTabMap);
        }
        assert(switchTab(kTabChat, debug, true, true, KEY_TOUCH, {319, 239}) == order[count - 1]);
    }

    assert(switchTab(kTabGags, false, true, true, KEY_X, {}) == kTabChat);
    assert(switchTab(kTabBook, false, true, true, KEY_Y, {}) == kTabMap);
    assert(switchTab(kTabBook, false, true, true, KEY_TOUCH, {4, 239}) == kTabToon);
    assert(switchTab(kTabMap, false, true, false, KEY_DRIGHT, {}) == kTabToon);
    assert(switchTab(kTabToon, false, true, false, KEY_DLEFT, {}) == kTabMap);
    assert(switchTab(kTabMap, false, true, false, KEY_TOUCH, {136, 239}) == kTabMap);
    assert(switchTab(kTabMap, false, true, false, KEY_X, {}) == kTabMap);
    assert(switchTab(kTabChat, false, false, true, KEY_Y, {}) == kTabChat);
    assert(switchTab(kTabChat, false, false, true, KEY_DRIGHT, {}) == kTabChat);
    assert(switchTab(kTabChat, true, false, true, KEY_DLEFT, {}) == kTabDebug);

    bool debug = false;
    int tab = kTabBook;
    assert(!prepareTab(tab, debug, false, false, 0) && tab == kTabBook);
    assert(prepareTab(tab, debug, false, true, 0) && tab == kTabChat);
    assert(prepareTab(tab, debug, false, false, KEY_SELECT) && debug && tab == kTabDebug);
    assert(prepareTab(tab, debug, true, true, KEY_SELECT) && !debug && tab == kTabMap);
    tab = kTabDebug;
    assert(prepareTab(tab, debug, true, true, 0) && tab == kTabMap);
    tab = -1;
    assert(prepareTab(tab, debug, true, true, 0) && tab == kTabMap);
    std::puts("tabs_test ok");
}
