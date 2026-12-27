// Drive the real SpeedChat menu through its public pad and touch entry points.
#include <cassert>
#include <climits>
#include <cstdio>
#include <cstring>

#include "core/log.h"
#include "render/ui_font.h"
#include "ui/chat_menu.h"
#include "ui/theme.h"

void tt::log::write(const char*, ...) {}
C2D_Font tt::render::uiFont() { return nullptr; }
namespace tt::ui::theme {
void roundRect(float, float, float, float, float, u32, float) {}
void clip(float, float, float, float) {}
void unclip() {}
void skyBand(float, float, float, float, float) {}
} // namespace tt::ui::theme

namespace {
using tt::ui::ChatMenu;
namespace sc = tt::sc;
ChatMenu menu;
constexpr float kBottom = 160;

void press(u32 key) {
    assert(menu.handleInput(key, 0, {}, kBottom) == key);
}

int pop() {
    int value = 0;
    assert(menu.popSpeech(value));
    return value;
}

void empty() {
    int value = 123;
    assert(!menu.popSpeech(value) && value == 123);
}

// Begin at the unfocused root and follow the generated parent links.
void openMenu(int index) {
    assert(index >= 0 && index < sc::kNumMenus);
    const int parent = sc::kMenus[index].parent;
    if (parent < 0) {
        assert(menu.menu() == 0);
        press(KEY_DDOWN);
        return;
    }
    openMenu(parent);
    const auto& m = sc::kMenus[parent];
    if (!strcmp(m.title, "TOONTASKS")) press(KEY_DDOWN); // skip MY TASKS
    for (int i = 0; i < m.numItems; ++i) {
        const auto& item = sc::kItems[m.firstItem + i];
        if (item.isMenu && item.value == index) {
            press(KEY_A);
            assert(menu.menu() == index);
            return;
        }
        press(KEY_DDOWN);
    }
    assert(false);
}

void allTerminals() {
    int checked = 0;
    for (int m = 0; m < sc::kNumMenus; ++m) {
        const auto& table = sc::kMenus[m];
        assert(table.firstItem + table.numItems <= sc::kNumItems);
        const int extra = !strcmp(table.title, "TOONTASKS") ? 1 : 0;
        for (int i = 0; i < table.numItems; ++i) {
            const auto& item = sc::kItems[table.firstItem + i];
            if (item.isMenu) continue;
            openMenu(m);
            for (int n = 0; n < i + extra; ++n) press(KEY_DDOWN);
            menu.draw(kBottom);
            press(KEY_A);
            assert(menu.menu() == 0);
            if (item.value != UINT16_MAX) assert(pop() == item.value);
            if (item.emote >= 0) assert(item.emote < 25 && pop() == -1 - item.emote);
            empty();
            ++checked;
        }
    }
    assert(checked == sc::kNumMenuTerminals + 24); // includes the standalone emotes
}

void chooseOk() {
    press(KEY_DDOWN);
    press(KEY_DUP); // wrap to the last root row
    press(KEY_A);
}

void sayHi() {
    menu.handleInput(KEY_TOUCH, 0, {90, 75}, kBottom); // HELLO
    menu.handleInput(KEY_TOUCH, 0, {90, 45}, kBottom); // Hi! and Wave
}

void speechBounds() {
    empty();
    for (int i = 0; i < ChatMenu::kQueueLen - 1; ++i) chooseOk();
    sayHi(); // one slot left, so only the phrase fits
    chooseOk(); // full
    assert(pop() == 3 && pop() == 3);
    sayHi(); // reuse the two slots at the front
    assert(pop() == 3 && pop() == 100 && pop() == 100 && pop() == -1);
    empty();

    uint8_t locked[25]{};
    menu.setEmoteAccess(locked);
    sayHi();
    assert(pop() == 100);
    empty();
    press(KEY_DDOWN);
    press(KEY_A); // EMOTIONS
    press(KEY_DUP); // last row, emote 24
    menu.draw(kBottom);
    press(KEY_A);
    empty();
    locked[24] = 1;
    menu.setEmoteAccess(locked);
    press(KEY_A);
    assert(pop() == -25);
    empty();
    menu.setEmoteAccess(nullptr);
}

void openTasks() {
    press(KEY_DDOWN);
    for (int i = 0; i < 6; ++i) press(KEY_DUP); // TOONTASKS
    press(KEY_A);
    press(KEY_A); // MY TASKS
    assert(menu.menu() == ChatMenu::kMyTasksMenu);
}

void taskBounds() {
    assert(!menu.taskPhrase(INT_MIN) && !menu.taskPhrase(INT_MAX));
    assert(!menu.taskPhrase(ChatMenu::kTaskCode - 1));
    assert(!menu.taskPhrase(ChatMenu::kTaskCode + ChatMenu::kQueueLen));
    for (int i = 0; i < ChatMenu::kQueueLen; ++i) assert(!menu.taskPhrase(ChatMenu::kTaskCode + i));

    tt::net::OwnQuests quests;
    quests.count = 1;
    quests.quests[0] = {101, 0, 1000, 0, 0};
    menu.setTasks(&quests);
    openTasks();
    press(KEY_A);
    for (int i = 1; i < ChatMenu::kQueueLen; ++i) chooseOk();
    quests.quests[0].progress = 1;
    ++quests.version;
    menu.setTasks(&quests);
    openTasks();
    press(KEY_A); // full, must not overwrite the queued copy
    int code = pop();
    const auto* task = menu.taskPhrase(code);
    assert(task && task->taskId == 101 && !task->progress && !strcmp(task->text, "I need to defeat a Flunky."));
    chooseOk(); // a non-task now owns this slot
    assert(!menu.taskPhrase(code));
    for (int i = 0; i < ChatMenu::kQueueLen; ++i) assert(pop() == 3);
    empty();

    // Two track choices with distinct NPCs supply seven lines each. The
    // trolley fills slot 16, so the following friend task must not replace it.
    quests.count = tt::net::kMaxQuests + 1;
    quests.quests[0] = {400, 0, 1001, 0, 0};
    quests.quests[1] = {401, 0, 1101, 0, 0};
    quests.quests[2] = {101, 0, 1000, 0, 0};
    quests.quests[3] = {110, 0, 1000, 0, 0};
    quests.quests[4] = {150, 0, 1000, 0, 0};
    ++quests.version;
    menu.setTasks(&quests);
    openTasks();
    press(KEY_DUP);
    menu.draw(kBottom);
    press(KEY_A);
    task = menu.taskPhrase(pop());
    assert(task && task->taskId == 110 && task->msgIndex == 0);

    openTasks();
    press(KEY_DUP);
    quests.count = 1;
    quests.quests[0].questId = UINT32_MAX;
    ++quests.version;
    menu.setTasks(&quests); // focused list shrinks to zero rows
    press(KEY_DDOWN);
    menu.draw(kBottom);
    assert(!menu.handleInput(KEY_A, 0, {}, kBottom));
    empty();
    press(KEY_B);
    assert(menu.menu() != ChatMenu::kMyTasksMenu);
    menu.setTasks(nullptr);
    press(KEY_DDOWN);
    press(KEY_A);
    press(KEY_A);
    assert(pop() == 1299);
    empty();
}
} // namespace

int main() {
    assert(menu.init());
    allTerminals();
    speechBounds();
    taskBounds();
    sayHi();
    menu.shutdown();
    assert(menu.init());
    empty();
    menu.shutdown();
    std::puts("sc_test menu: generated rows, speech FIFO, emote access and task slots PASS");
}
