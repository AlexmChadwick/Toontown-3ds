// Host tests for the pad focus model (source/ui/focus.*) and every panel's focus table
// (source/ui/pad_tables.*): grid moves, wrapping, disabled entries, touch, rebuilds that keep
// the focus without log spam, and where the D-Pad goes on each real panel layout.
#include <cstdio>
#include <cstring>

#include "core/input.h"
#include "core/log.h"
#include "ui/focus.h"
#include "ui/pad_tables.h"

using namespace tt::ui;

namespace {

int gFailures = 0;
int gChecks = 0;

#define CHECK(cond)                                                          \
    do {                                                                     \
        ++gChecks;                                                           \
        if (!(cond)) {                                                       \
            ++gFailures;                                                     \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
        }                                                                    \
    } while (0)

const touchPosition kNoTouch{0, 0};

// Presses one button and returns the activated id (-1 for none).
int press(FocusGroup& group, u32 key) {
    int activated = -1;
    group.handleInput(key, kNoTouch, &activated);
    return activated;
}

int tap(FocusGroup& group, int x, int y) {
    int activated = -1;
    const touchPosition touch{static_cast<uint16_t>(x), static_cast<uint16_t>(y)};
    group.handleInput(KEY_TOUCH, touch, &activated);
    return activated;
}

bool lastLogIs(const char* line) {
    return std::strcmp(tt::log::recent(0), line) == 0;
}

void testSticksAndResume() {
    using namespace tt::input;
    ResumeState events;
    CHECK(events.take() == Resume::None);
    events.restore();
    CHECK(events.take() == Resume::Home);
    CHECK(events.take() == Resume::None);
    events.wake();
    events.restore();
    CHECK(events.take() == Resume::Wake);
    CHECK(events.take() == Resume::None);
    events.restore();
    events.wake();
    CHECK(events.take() == Resume::Wake);

    CHECK(axis(-32768) == -1 && axis(32767) == 1);
    CHECK(axis(150) == 1 && axis(-150) == -1);
    CHECK(axis(24) == 0 && axis(-24) == 0 && axis(0) == 0);
    CHECK(axis(25) > 0 && axis(-25) == -axis(25));
    CHECK(axis(87) == .5f && axis(-87) == -.5f);

    Filter filter;
    touchPosition point{12, 34};
    circlePosition pad{100, -120}, camera{0, 65};
    const u32 stale = KEY_START | KEY_SELECT | KEY_TOUCH | KEY_DDOWN | KEY_A;
    u32 held = stale, down = stale;
    filter.sample(true, held, down, point, pad, camera);
    CHECK(!held && !down && !point.px && !point.py);
    CHECK(!pad.dx && !pad.dy && !camera.dx && !camera.dy);

    // The sticks rearm independently. B is new even while A stays held.
    pad = {24, -24};
    camera = {25, 0};
    held = down = stale | KEY_B;
    filter.sample(false, held, down, point, pad, camera);
    CHECK(held == KEY_B && down == KEY_B && !camera.dx);
    pad = {-110, 90};
    held = down = KEY_A;
    filter.sample(false, held, down, point, pad, camera);
    CHECK(!held && !down && pad.dx == -110 && pad.dy == 90);
    camera = {0, -150};
    held = down = KEY_DDOWN;
    filter.sample(false, held, down, point, pad, camera);
    CHECK(camera.dy == -150 && down == KEY_DDOWN);
    held = down = KEY_A;
    filter.sample(false, held, down, point, pad, camera);
    CHECK(held == KEY_A && down == KEY_A);

    // Old hardware has no camera sample. A neutral resume needs no extra frame.
    pad = camera = {};
    held = down = 0;
    filter.sample(true, held, down, point, pad, camera);
    pad = {0, 150};
    filter.sample(false, held, down, point, pad, camera);
    CHECK(pad.dy == 150 && !camera.dx && !camera.dy);
}

void testDirectionEdges() {
    u32 held = KEY_DUP | KEY_DRIGHT | KEY_A, down = held;
    tt::input::filterDirections(held, down);
    CHECK(down == (KEY_DUP | KEY_A));
    CHECK(held == (KEY_DUP | KEY_DRIGHT | KEY_A));
    down = KEY_DRIGHT;
    tt::input::filterDirections(held, down);
    CHECK(down == KEY_DRIGHT);
    held = down = kDpadKeys | KEY_B;
    tt::input::filterDirections(held, down);
    CHECK(held == KEY_B && down == KEY_B);
}

void testStylus() {
    using namespace tt::input;
    Filter filter;
    Tap tap;
    circlePosition pad{}, camera{};
    auto scan = [&](u32 keys, touchPosition point, bool resume = false) {
        u32 down = keys;
        filter.sample(resume, keys, down, point, pad, camera);
        if (resume) tap = {};
        tap.update(down, keys, point);
        return down;
    };
    CHECK(!scan(KEY_TOUCH, {0, 0}));
    CHECK(!scan(KEY_TOUCH, {320, 1}));
    CHECK(scan(KEY_TOUCH, {20, 20}) == KEY_TOUCH);
    CHECK(!scan(KEY_TOUCH, {28, 20}));
    CHECK(!scan(KEY_TOUCH, {1, 240}));
    CHECK(tap.tracking && tap.last.px == 28);
    scan(0, {});
    CHECK(tap.released && tap.inside(20, 20, 9, 1));
    CHECK(!tap.inside(21, 20, 9, 1) && !tap.inside(20, 20, 8, 1));
    scan(0, {});
    CHECK(!tap.released);
    scan(KEY_TOUCH, {20, 20});
    scan(KEY_TOUCH, {26, 26});
    scan(KEY_TOUCH, {20, 20});
    scan(0, {});
    CHECK(!tap.released);
    scan(KEY_TOUCH, {20, 20});
    scan(0, {}, true);
    CHECK(!tap.released);
    scan(KEY_TOUCH, {319, 239}, true);
    CHECK(!scan(KEY_TOUCH, {319, 239}) && !tap.tracking);
    scan(0, {});
    CHECK(!tap.released && scan(KEY_TOUCH, {319, 239}) == KEY_TOUCH);
    scan(0, {});
    CHECK(tap.released);
}

void testList() {
    FocusGroup group("list");
    group.addItem(10, 10, 20, 100, 25);
    group.addItem(20, 10, 50, 100, 25);
    group.addItem(30, 10, 80, 100, 25);
    CHECK(!group.hasFocus());
    CHECK(press(group, KEY_A) == -1); // nothing focused: A is not used
    group.move(0, 1);
    CHECK(group.focusedId() == 10); // the first press focuses the first item
    CHECK(lastLogIs("padnav: list focus 0"));
    group.move(0, 1);
    CHECK(group.focusedId() == 20);
    group.move(0, 1);
    CHECK(group.focusedId() == 30);
    group.move(0, 1);
    CHECK(group.focusedId() == 10); // wraps to the top
    group.move(0, -1);
    CHECK(group.focusedId() == 30); // and back to the bottom
    CHECK(press(group, KEY_A) == 30);
    CHECK(lastLogIs("padnav: list activate 30"));
    group.moveLinear(1);
    CHECK(group.focusedId() == 10);
    group.blur();
    CHECK(!group.hasFocus());
    CHECK(lastLogIs("padnav: list blur"));
}

void testDisabledSkipped() {
    FocusGroup group("disabled");
    group.addItem(1, 10, 20, 50, 20);
    group.addItem(2, 70, 20, 50, 20, false);
    group.addItem(3, 130, 20, 50, 20);
    group.setFocus(0);
    group.move(1, 0);
    CHECK(group.focusedId() == 3);
    group.move(-1, 0);
    CHECK(group.focusedId() == 1);
    group.move(-1, 0);
    CHECK(group.focusedId() == 3); // wraps past the disabled one
    CHECK(!group.setFocus(1));
    CHECK(tap(group, 80, 25) == -1); // a disabled control ignores touch
    group.setItemEnabled(2, false);
    CHECK(!group.hasFocus()); // disabling the focused item drops the focus
}

void testGridAndWrap() {
    FocusGroup group("grid");
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) group.addItem(r * 10 + c, 10.0f + c * 40.0f, 10.0f + r * 30.0f, 35.0f, 25.0f);
    }
    group.setFocusById(11);
    group.move(1, 0);
    CHECK(group.focusedId() == 12);
    group.move(1, 0);
    CHECK(group.focusedId() == 10); // a row wraps within itself
    group.move(0, 1);
    CHECK(group.focusedId() == 20);
    group.move(0, 1);
    CHECK(group.focusedId() == 0); // a column wraps within itself
    group.move(-1, 0);
    CHECK(group.focusedId() == 2);
}

void testTouch() {
    FocusGroup group("touch");
    group.addItem(100, 20, 20, 60, 30);
    group.addItem(200, 100, 20, 60, 30);
    CHECK(tap(group, 120, 30) == 200);
    CHECK(group.focusedId() == 200); // a touch moves the focus there
    CHECK(tap(group, 80, 30) == -1); // half-open: x = 80 is past the first button
    CHECK(tap(group, 100, 20) == 200);
    int activated = -1;
    const touchPosition touch{30, 30};
    group.handleInput(KEY_TOUCH, touch, &activated, false);
    CHECK(activated == -1);
    CHECK(group.focusedId() == 100); // focus only
}

void testRebuildKeepsFocusQuietly() {
    FocusGroup group("rebuild");
    group.addItem(5, 0, 0, 10, 10);
    group.addItem(6, 20, 0, 10, 10);
    group.setFocusById(6);
    tt::log::write("marker");
    for (int frame = 0; frame < 3; ++frame) {
        group.rebuild();
        group.addItem(5, 0, 0, 10, 10);
        group.addItem(6, 20, 0, 10, 10);
    }
    CHECK(group.focusedId() == 6);
    CHECK(lastLogIs("marker")); // no "focus" line every frame
    group.rebuild();
    group.addItem(5, 0, 0, 10, 10);
    group.addItem(6, 20, 0, 10, 10, false);
    CHECK(!group.hasFocus()); // the focused control went away
    group.clear();
    CHECK(group.count() == 0);
}

void testBattleTable() {
    namespace b = pad::battle;
    FocusGroup group("battle");
    const bool cogs[b::kMaxCogs] = {true, false, true, true};
    bool usable[b::kTracks * b::kLevels] = {};
    usable[4 * b::kLevels + 0] = true; // throw 1
    usable[4 * b::kLevels + 1] = true; // throw 2
    usable[5 * b::kLevels + 0] = true; // squirt 1
    pad::buildBattleInput(group, 4, cogs, usable, false);
    CHECK(group.count() == 4 + 49 + 4); // the cogs, the grid, Fire / Pass / Run / SOS
    group.setFocusById(b::gagId(4, 0));
    group.move(1, 0);
    CHECK(group.focusedId() == b::gagId(4, 1));
    group.move(1, 0);
    CHECK(group.focusedId() == b::gagId(4, 0)); // locked levels are skipped
    group.move(0, 1);
    CHECK(group.focusedId() == b::gagId(5, 0));
    group.move(0, 1);
    CHECK(group.focusedId() == b::kIdPass); // Pass sits under the first gag column
    group.move(1, 0);
    CHECK(group.focusedId() == b::kIdPass); // nothing else on that row
    group.move(-1, 0);
    CHECK(group.focusedId() == b::kIdPass); // Fire is disabled without pink slips
    group.move(0, 1);
    CHECK(group.focusedId() != b::kIdRun && group.focusedId() != b::kIdSos); // disabled too: wraps past them
    group.setFocusById(b::gagId(4, 0));
    group.move(0, -1);
    CHECK(group.focusedId() >= b::kIdCog0 && group.focusedId() < b::kIdCog0 + b::kMaxCogs);
    CHECK(group.focusedId() != b::kIdCog0 + 1); // the defeated cog is skipped
    // A tap on the touch rectangles lands on the same controls.
    CHECK(tap(group, int(b::kCogX + 2 * (b::kCogW + b::kCogGap)) + 5, int(b::kCogY) + 5) == b::kIdCog0 + 2);
    CHECK(tap(group, int(b::kPassX) + 5, int(b::kBtnY) + 5) == b::kIdPass);
    // Every frame rebuilds the table; the focus stays.
    group.setFocusById(b::gagId(5, 0));
    pad::buildBattleInput(group, 4, cogs, usable, true, true, true);
    CHECK(group.focusedId() == b::gagId(5, 0));
    // InventoryNew's 2 x 2 block: Fire | Pass over Run | SOS.
    group.setFocusById(b::kIdPass);
    group.move(-1, 0);
    CHECK(group.focusedId() == b::kIdFire);
    group.move(0, 1);
    CHECK(group.focusedId() == b::kIdRun);
    group.move(1, 0);
    CHECK(group.focusedId() == b::kIdSos);
    group.move(0, -1);
    CHECK(group.focusedId() == b::kIdPass);
    CHECK(tap(group, int(b::kSosX) + 5, int(b::kRow2Y) + 5) == b::kIdSos);
    CHECK(tap(group, int(b::kFireX) + 5, int(b::kBtnY) + 5) == b::kIdFire);
    // The SOS panel: eight cards a view, Back, and the page button when there are more.
    bool callable[b::kSosPerView] = {true, false, true, true, true};
    pad::buildBattleSos(group, 5, callable, true);
    CHECK(group.count() == 5 + 2);
    group.setFocusById(b::kIdSosCard0);
    group.move(1, 0);
    CHECK(group.focusedId() == b::kIdSosCard0 + 2); // a card with no calls left is skipped
    group.move(0, 1);
    CHECK(group.focusedId() == b::kIdSosCard0 + 4 || group.focusedId() == b::kIdBack);
    CHECK(tap(group, int(b::kBackX) + 5, int(b::kRow2Y) + 5) == b::kIdSosPage);
    // The Fire panel: the Cog cards and Back.
    const bool fire[b::kMaxCogs] = {true, false, true, false};
    pad::buildBattleFire(group, 4, fire);
    CHECK(group.count() == 4 + 1);
    group.setFocusById(b::kIdCog0);
    group.move(1, 0);
    CHECK(group.focusedId() == b::kIdCog0 + 2);
    group.move(0, 1);
    CHECK(group.focusedId() == b::kIdBack);
    pad::buildBattleReward(group);
    CHECK(group.count() == 1 && group.item(0).id == b::kIdContinue);
}

void testQuestTables() {
    namespace q = pad::quest;
    FocusGroup group("quest");
    pad::buildQuestChoices(group, 3);
    CHECK(group.count() == 4);
    CHECK(!group.hasFocus()); // no card until the D-Pad is used
    group.move(0, 1);
    CHECK(group.focusedId() == 0);
    group.move(0, 1);
    group.move(0, 1);
    CHECK(group.focusedId() == 2);
    group.move(0, 1);
    CHECK(group.focusedId() == q::kIdCancel);
    CHECK(tap(group, 20, int(q::kCardY + q::kCardH + q::kCardGap) + 5) == 1);
    pad::buildTrackChoices(group, 4);
    group.setFocusById(0);
    group.move(1, 0);
    CHECK(group.focusedId() == 1);
    group.move(0, 1);
    CHECK(group.focusedId() == 3);
    group.move(0, 1);
    CHECK(group.focusedId() == q::kIdCancel);
    pad::buildQuestPages(group);
    CHECK(group.count() == 1 && group.item(0).id == q::kIdNext);
}

void testClosetAndTailor() {
    FocusGroup closet("closet");
    pad::buildCloset(closet);
    closet.setFocusById(pad::closet::kIdDone);
    CHECK(press(closet, KEY_A) == pad::closet::kIdDone);
    closet.move(1, 0);
    CHECK(closet.focusedId() == pad::closet::kIdCancel);
    CHECK(tap(closet, 170, 200) == pad::closet::kIdDone);

    FocusGroup tailor("tailor");
    pad::buildTailor(tailor);
    tailor.setFocusById(pad::tailor::kIdShorts);
    tailor.move(0, 1);
    CHECK(tailor.focusedId() == pad::tailor::kIdDone);
    tailor.move(1, 0);
    CHECK(tailor.focusedId() == pad::tailor::kIdCancel);
    tailor.move(0, -1);
    CHECK(tailor.focusedId() == pad::tailor::kIdShorts);
}

void testCounterButtons() {
    namespace c = pad::counter;
    FocusGroup group("shop");
    pad::buildCounterButtons(group);
    CHECK(group.count() == 4);
    group.setFocusById(c::kIdDone);
    group.move(1, 0);
    CHECK(group.focusedId() == c::kIdCancel);
    group.move(1, 0);
    CHECK(group.focusedId() == c::kIdMinus); // the row wraps
    group.move(-1, 0);
    CHECK(group.focusedId() == c::kIdCancel);
    CHECK(group.itemAt(c::kPlusX + 1, c::kBtnY + 1) == 1);
}

void testHoodRow() {
    namespace h = pad::hoods;
    FocusGroup group("map");
    pad::buildHoodRow(group, h::kTabHomeX);
    CHECK(group.count() == 1 + h::kCount);
    group.move(0, 1);
    CHECK(group.focusedId() == 0); // the row first
    group.move(0, 1);
    CHECK(group.focusedId() == h::kIdHome); // Home is the row below
    group.move(0, -1);
    CHECK(group.focusedId() >= 1 && group.focusedId() <= 3); // the hood above Home
    group.setFocusById(h::kCount - 1);
    group.move(1, 0);
    CHECK(group.focusedId() == 0);
    // Home clears the laff pocket on the tab; the tab bar's tabs start after it.
    CHECK(h::kTabHomeX >= pad::kLaffPocketW);
    CHECK(h::kHomeY + h::kHomeH <= pad::kTabBarY);
    CHECK(pad::tabX(0, 5) == pad::kLaffPocketW && pad::tabX(5, 5) == pad::kScreenW);
    // A touch anywhere in a hood's column hits it, as the old px / width test did.
    for (int i = 0; i < h::kCount; ++i) {
        CHECK(tap(group, int(i * h::kHoodW), int(h::kRowY)) == i);
        CHECK(tap(group, int((i + 1) * h::kHoodW) - 1, int(h::kRowY + h::kRowH) - 1) == i);
    }
}

void testToonAndBookTabs() {
    namespace t = pad::toon;
    FocusGroup group("tab_toon");
    pad::buildToonTab(group, true);
    CHECK(group.count() == 1);
    group.move(0, 1);
    CHECK(group.focusedId() == t::kIdBook);
    pad::buildToonTab(group, false);
    CHECK(group.count() == 3 + t::kNumColors);
    CHECK(!group.hasFocus());
    group.move(0, 1);
    CHECK(group.focusedId() == t::kIdTarget0);
    group.move(0, 1);
    CHECK(group.focusedId() == 0 || group.focusedId() == 1); // the swatch under "Body"
    group.setFocusById(0);
    group.move(0, 1);
    CHECK(group.focusedId() == t::kSwCols);
    group.move(0, 1);
    CHECK(group.focusedId() == 2 * t::kSwCols);
    group.move(1, 0);
    CHECK(group.focusedId() == 2 * t::kSwCols + 1);
    group.setFocusById(t::kSwCols - 1);
    group.move(1, 0);
    CHECK(group.focusedId() == 0); // rows wrap

    namespace b = pad::booktab;
    FocusGroup book("tab_book");
    pad::buildBookTab(book);
    CHECK(book.count() == b::kCount);
    book.move(0, 1);
    CHECK(book.focusedId() == 0);
    book.move(1, 0);
    CHECK(book.focusedId() == 1);
    book.move(0, 1);
    CHECK(book.focusedId() == 1 + b::kCols); // straight down a column
    book.move(0, 1);
    CHECK(book.focusedId() == 1 + 2 * b::kCols);
    // Every button sits inside the content area, above the tab bar (y 208).
    for (int i = 0; i < b::kCount; ++i) {
        const float x = b::kX0 + (i % b::kCols) * b::kStepX, y = b::kY0 + (i / b::kCols) * b::kStepY;
        CHECK(x >= 0 && x + b::kBtnW <= pad::kScreenW && y + b::kBtnH <= 208.0f);
        CHECK(tap(book, int(x + b::kBtnW / 2), int(y + b::kBtnH / 2)) == i);
    }
}

void testBookTables() {
    namespace k = pad::book;
    FocusGroup options("book_options");
    pad::buildBookOptions(options);
    CHECK(options.count() == 10);
    options.setFocusById(k::kIdStereo);
    options.move(0, 1);
    CHECK(options.focusedId() == k::kIdLodBias);
    options.move(0, 1);
    CHECK(options.focusedId() == k::kIdMusicMinus);
    options.move(1, 0);
    CHECK(options.focusedId() == k::kIdMusicPlus);
    options.move(0, 1);
    CHECK(options.focusedId() == k::kIdSfxPlus);
    options.move(-1, 0);
    CHECK(options.focusedId() == k::kIdSfxMinus);
    options.move(0, 1);
    CHECK(options.focusedId() == k::kIdDebugHud);
    options.move(0, 1);
    CHECK(options.focusedId() == k::kIdStressMinus);
    options.move(0, 1);
    CHECK(options.focusedId() == k::kIdQuit);
    options.move(0, 1);
    CHECK(options.focusedId() == k::kIdStereo);
    // The old touch rectangles (24 px wide steppers) still hit.
    CHECK(tap(options, 80 + 23, 78 + 10) == k::kIdMusicMinus);

    FocusGroup depts("book_cogs");
    pad::buildBookDepartments(depts);
    CHECK(depts.count() == k::kDepts);
    depts.setFocusById(3);
    depts.move(1, 0);
    CHECK(depts.focusedId() == 0);

    FocusGroup fish("book_fish");
    pad::buildBookFishArrows(fish);
    CHECK(fish.count() == 2 && fish.item(1).id == k::kIdGenusNext);

    FocusGroup sos("book_sos");
    pad::buildBookSosPage(sos);
    CHECK(sos.count() == 1 && sos.item(0).id == k::kIdSosPage);
}

} // namespace

int main() {
    testSticksAndResume();
    testDirectionEdges();
    testStylus();
    testList();
    testDisabledSkipped();
    testGridAndWrap();
    testTouch();
    testRebuildKeepsFocusQuietly();
    testBattleTable();
    testQuestTables();
    testClosetAndTailor();
    testCounterButtons();
    testHoodRow();
    testToonAndBookTabs();
    testBookTables();
    std::printf("padnav_test: %d checks, %d failures\n", gChecks, gFailures);
    return gFailures == 0 ? 0 : 1;
}
