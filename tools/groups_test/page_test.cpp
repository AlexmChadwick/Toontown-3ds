#include "ui/book_pages/page_groups.h"
#include "ui/state.h"
#include "ui/theme.h"

#include <cassert>
#include <cstdio>
#include <cstring>

// PageGroups and FocusGroup run unchanged. The host has no text or GPU backend.
namespace tt::ui {
bool PageText::init(size_t) { return true; }
void PageText::shutdown() {}
float PageText::fit(float, float, float, u32, float, const char*, ...) { return 0; }
float PageText::centered(float, float, float, u32, float, const char*, ...) { return 0; }
float PageText::right(float, float, float, u32, float, const char*, ...) { return 0; }
int PageText::wrap(float, float, float, u32, float, float, int, const char*) { return 0; }

namespace theme {
void paper(float, float, float, float, float, u32, u32, float) {}
void button(float, float, float, float, u32, u32, bool, float, float) {}
u32 shade(u32 color, float) { return color; }
} // namespace theme
} // namespace tt::ui

using namespace tt;

int main() {
    ui::PageGroups page;
    ui::State state;
    groups::GroupsState board;
    board.selfId = 42;
    ui::BookDrawContext context;
    context.state = &state;
    context.groups = &board;
    context.selfId = board.selfId;
    auto press = [&](u32 key) { return page.handleInput(key, {}, context); };
    auto tap = [&](uint16_t x, uint16_t y) { return page.handleInput(KEY_TOUCH, {x, y}, context); };

    assert(std::strcmp(page.title(), "Groups") == 0);
    assert(std::strcmp(page.tabName(), "Groups") == 0);
    page.enter();
    assert(!page.hideTabs());
    assert(tap(57, 70) == 0 && !page.hideTabs());

    board.managerId = groups::kManagerDoId;
    assert(press(KEY_DDOWN) == KEY_DDOWN);
    assert(press(KEY_A) == KEY_A && page.hideTabs());
    assert(state.groupsCmd == 0);
    assert(press(KEY_B) == KEY_B && !page.hideTabs());
    assert(press(KEY_B) == 0);

    assert(tap(161, 70) == KEY_TOUCH && page.hideTabs());
    assert(tap(160, 215) == KEY_TOUCH && !page.hideTabs());
    assert(state.groupsCmd == 0);
    assert(tap(265, 70) == KEY_TOUCH && page.hideTabs());
    float x, y;
    groups::pickCell(5, &x, &y);
    assert(tap(uint16_t(x + 4), uint16_t(y + 4)) == KEY_TOUCH && !page.hideTabs());
    assert(state.groupsCmd == groups::kCmdCreate);
    assert(state.groupsKind == groups::kTask && state.groupsTarget == 5);
    state.groupsCmd = 0;

    groups::GroupView rows[2]{};
    rows[0].id = 10;
    rows[0].leader = rows[0].members[0] = 11;
    rows[0].memberCount = 1;
    rows[0].maxSize = 4;
    rows[1] = rows[0];
    rows[1].id = 20;
    rows[1].maxSize = 1;
    assert(board.applyBoard(1, rows, 2));
    assert(tap(160, 174) == KEY_TOUCH);
    assert(state.groupsCmd == groups::kCmdJoin && state.groupsId == 10);
    state.groupsCmd = 0;
    assert(press(KEY_DDOWN) == KEY_DDOWN);
    press(KEY_A);
    assert(state.groupsCmd == 0);
    assert(press(KEY_DUP) == KEY_DUP);
    assert(press(KEY_A) == KEY_A && state.groupsCmd == groups::kCmdJoin);
    assert(press(KEY_DDOWN) == KEY_DDOWN);
    state.groupsCmd = 0;

    // The selected second row disappeared. Input resolves the current board.
    rows[0].leader = rows[0].members[0] = board.selfId;
    assert(board.applyBoard(2, rows, 1));
    assert(tap(57, 70) == 0 && !page.hideTabs());
    assert(tap(160, 174) == KEY_TOUCH && state.groupsCmd == groups::kCmdLeave);
    state.groupsCmd = 0;
    assert(board.applyBoard(3, rows, 0));
    assert(tap(160, 174) == 0 && state.groupsCmd == 0);

    assert(tap(57, 70) == KEY_TOUCH && page.hideTabs());
    page.exit();
    assert(!page.hideTabs());
    page.shutdown();
    std::puts("groups page input ok");
}
