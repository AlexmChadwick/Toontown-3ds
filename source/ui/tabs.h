#pragma once

#include "ui/pad_tables.h"

namespace tt::ui {

enum Tab : int { kTabMap, kTabChat, kTabToon, kTabGags, kTabBook, kTabDebug, kTabCount };

inline int tabCount(bool debug) { return debug ? kTabCount : kTabDebug; }

inline float tabWidth(bool debug) { return (pad::kScreenW - pad::kLaffPocketW) / tabCount(debug); }

inline bool isTabShown(int tab, bool book, bool chat) {
    if (tab == kTabChat) return chat;
    return tab == kTabDebug || (tab >= kTabMap && tab <= kTabBook && book);
}

inline int firstVisibleTab(bool debug, bool book, bool chat) {
    for (int tab = 0; tab < tabCount(debug); ++tab) {
        if (isTabShown(tab, book, chat)) return tab;
    }
    return -1;
}

// Resolve the starting tab before dispatching focused controls or the Book shortcut.
inline bool prepareTab(int& tab, bool& debug, bool book, bool chat, u32 down) {
    if (tab < 0 || tab >= tabCount(debug)) tab = kTabMap;
    if (down & KEY_SELECT) {
        debug = !debug;
        tab = debug ? kTabDebug : kTabMap;
    }
    if (isTabShown(tab, book, chat)) return true;
    const int first = firstVisibleTab(debug, book, chat);
    if (first < 0) return false;
    tab = first;
    return true;
}

// The caller has resolved a visible tab and offered input to its focused controls.
inline int switchTab(int tab, bool debug, bool book, bool chat, u32 down, const touchPosition& touch) {
    const int count = tabCount(debug);
    if (down & KEY_DLEFT) {
        do tab = (tab + count - 1) % count;
        while (!isTabShown(tab, book, chat));
    }
    if (down & KEY_DRIGHT) {
        do tab = (tab + 1) % count;
        while (!isTabShown(tab, book, chat));
    }
    if ((down & KEY_X) && chat) tab = kTabChat;
    if ((down & KEY_Y) && book) tab = kTabMap;
    if ((down & KEY_TOUCH) && touch.px < pad::kLaffPocketW && touch.py >= pad::kLaffPocketTop) {
        if (book) tab = kTabToon;
    } else if ((down & KEY_TOUCH) && touch.py >= pad::kTabBarY) {
        int touched = static_cast<int>((touch.px - pad::kLaffPocketW) / tabWidth(debug));
        if (touched >= count) touched = count - 1;
        if (isTabShown(touched, book, chat)) tab = touched;
    }
    return tab;
}

} // namespace tt::ui
