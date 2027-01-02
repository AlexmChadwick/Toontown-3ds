// Draws the real panels with the shipped textures and fonts and fails when any label they show is
// under 4.5:1 against the pixels behind it (docs/design/contrast.md).
//   contrast_test <repository root> [picture directory]
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "host_draw.h"

// The panels keep their state private and normally fill it from a live server.
#define private public
#include "game/front_end.h"
#include "net/client.h"
#include "quest/quest_data.h"
#include "render/ui.h"
#include "render/ui_font.h"
#include "ui/disguise_tables.h"
#include "ui/gag_data.h"
#include "ui/hud.h"
#include "ui/inventory_art.h"
#include "ui/pad_tables.h"
#include "ui/purchase_art.h"
#include "ui/sos_tables.h"
#include "ui/theme.h"
#undef private

using namespace tt;
using namespace tt::ui;
using game::FrontEnd;
using game::FrontScreen;

namespace {

constexpr double kText = 4.5, kIcon = 3.0;
int gFailures = 0, gChecked = 0, gScenes = 0;
std::string gPictures, gScene;
std::map<std::string, double> gLowest;

void fail(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void fail(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    std::printf("FAIL %s: ", gScene.c_str());
    std::vprintf(fmt, ap);
    std::printf("\n");
    va_end(ap);
    ++gFailures;
}

// Draw one picture and judge every label in it. `need`: labels that must be there, so a scene
// that silently draws nothing cannot pass.
void scene(const std::string& name, const std::vector<std::string>& need, const std::function<void()>& draw,
           int w = 320) {
    gScene = name;
    ++gScenes;
    host::begin(w, 240);
    draw();
    for (const host::Label& l : host::labels()) {
        if (l.backing) continue;
        if (l.visible < 0.5f) {
            // A label under a dialog is not read. Hidden by its own panel is a bug.
            const bool wanted = std::find(need.begin(), need.end(), l.text) != need.end();
            if (wanted) fail("\"%s\" is hidden (%.0f%% visible)", l.text.c_str(), l.visible * 100);
            continue;
        }
        ++gChecked;
        double& low = gLowest.emplace(name, 99.0).first->second;
        low = std::min(low, l.ratio);
        if (l.ratio < kText)
            fail("\"%s\" %.2f:1, ink %06X on %06X%s", l.text.c_str(), l.ratio, __builtin_bswap32(l.color) >> 8,
                 __builtin_bswap32(l.under) >> 8, l.outlined ? " (outline)" : "");
    }
    for (const std::string& n : need) {
        bool found = false;
        for (const host::Label& l : host::labels()) found |= !l.backing && l.text == n;
        if (!found) fail("\"%s\" was not drawn", n.c_str());
    }
    if (!gPictures.empty()) {
        std::string file = name;
        for (char& c : file)
            if (!isalnum(static_cast<unsigned char>(c))) c = '_';
        host::savePpm(gPictures + "/" + file + ".ppm");
    }
}

// Two colours that must be told apart without reading text.
void expectIcon(const char* what, u32 a, u32 b) {
    const double r = host::contrast(a, b);
    if (r < kIcon) fail("%s %.2f:1", what, r);
}

touchPosition at(float x, float y) { return {u16(x), u16(y)}; }

// ---- battle ----
struct Gags {
    u8 count[7][7];
    u16 exp[7];
    u8 access[7];
    BattleGags view() const { return {count, exp, access}; }
    explicit Gags(bool all = true) {
        for (int t = 0; t < 7; ++t) {
            exp[t] = 10000;
            access[t] = all || t == 4 || t == 5;
            for (int l = 0; l < 7; ++l) count[t][l] = u8((t + l) % 4 ? 3 + l : 0);
        }
    }
};

world::BattleView fight() {
    world::BattleView v;
    v.phase = world::BattlePhase::Input;
    v.status = "Click a gag to attack";
    v.numCogs = 3;
    const char* names[] = {"Flunky", "Tightwad", "Cold Caller"};
    const char* codes[] = {"f", "tw", "cc"};
    for (int i = 0; i < 3; ++i) {
        auto& c = v.cogs[i];
        c = {};
        c.doId = i + 1;
        std::snprintf(c.name, sizeof c.name, "%s", names[i]);
        std::snprintf(c.code, sizeof c.code, "%s", codes[i]);
        c.level = i + 2;
        c.hp = 6;
        c.maxHp = 12;
        c.active = i != 2;
        c.lured = i == 1;
    }
    v.numToons = 4;
    const int hp[] = {50, 9, 0, 9};
    for (int i = 0; i < 4; ++i) {
        auto& t = v.toons[i];
        t = {};
        t.doId = i + 10;
        std::snprintf(t.name, sizeof t.name, "Toon %d", i);
        t.active = i != 3;
        t.running = i == 3; // gone: the grey card
        t.local = i == 0;
        t.hp = hp[i];
        t.maxHp = 52;
        t.species = i;
        t.rgb[0] = 0.9f;
        t.rgb[1] = t.rgb[2] = 0.5f;
        t.choice = i == 1 ? world::BattleToonView::kChoicePass : world::BattleToonView::kChoiceNone;
    }
    return v;
}

void battle() {
    BattlePanel p;
    p.init();
    const Gags gags, few(false);
    world::BattleView v = fight();
    auto show = [&](const Gags& g) { return [&p, &v, &g] { p.draw(v, g.view()); }; };
    auto input = [&](u32 keys, touchPosition t) { p.handleInput(keys, t, v, gags.view()); };

    v.canRun = v.canFire = v.canSos = true;
    v.pinkSlips = 1;
    input(0, {});
    scene("battle usable", {"FIRE", "PASS", "RUN", "SOS", "Flunky", "Level 2", "Lured", "9/52", "50/52", "4"}, show(gags));
    if (!invArtReady()) fail("the inventory art is not loaded: this is not what the 3DS draws");
    scene("battle two tracks", {"FIRE", "PASS", "4"}, show(few));

    v.canRun = v.canFire = v.canSos = false;
    v.phase = world::BattlePhase::Chosen;
    scene("battle unusable", {"FIRE", "PASS", "RUN", "SOS", "4"}, show(gags));

    v.phase = world::BattlePhase::Input;
    v.canFire = v.canSos = true;
    for (const SosCardDef& def : kSosCards) { // a card of each track, with and without calls left
        bool seen = false;
        for (int i = 0; i < v.numSosCards; ++i) seen |= findSosCard(v.sosCards[i].npcId)->track == def.track;
        if (!seen && v.numSosCards < 8) v.sosCards[v.numSosCards++] = {u16(def.npcId), 2};
    }
    input(0, {});
    input(KEY_TOUCH, at(pad::battle::kSosX + 10, pad::battle::kRow2Y + 8));
    scene("battle sos", {"Call which friend?", "2 Remaining"}, show(gags));
    for (int i = 0; i < v.numSosCards; ++i) v.sosCards[i].count = 0;
    scene("battle sos used", {"0 Remaining"}, show(gags));
    v.numSosCards = 0;
    scene("battle sos none", {"No friends to call!"}, show(gags));
    input(KEY_B, {});
    input(KEY_TOUCH, at(pad::battle::kFireX + 10, pad::battle::kBtnY + 8));
    v.cogs[1].lured = true;
    scene("battle fire", {"Fire which Cog?", "Fire"}, show(gags));
    p.shutdown();
}

void rewards() {
    BattlePanel p;
    p.init();
    world::BattleView v = fight();
    v.phase = world::BattlePhase::Reward;
    v.numCogs = 0;
    v.numRewardRows = gags::kTracks;
    v.cogsDefeated = 3;
    const Gags gags;
    auto draw = [&] { p.draw(v, gags.view()); };
    auto fill = [&](float part, int earned) {
        for (int t = 0; t < gags::kTracks; ++t) {
            const int next = gags::kLevelExp[t][1];
            v.reward[t] = {t, earned, std::min(int(next * part), next - 1) - earned};
        }
    };
    constexpr int kX = 76, kW = 116; // the bar in BattlePanel::draw
    std::vector<u32> empty;
    fill(0, 0);
    scene("reward empty", {"Continue", "Throw"}, draw);
    for (int t = 0; t < gags::kTracks; ++t)
        for (int x = 0; x < 320; ++x) empty.push_back(host::pixel(x, 49 + t * 18 - 1));
    for (float part : {0.25f, 0.5f, 0.75f, 1.0f}) {
        fill(part, 5);
        scene("reward " + std::to_string(int(part * 100)), {"Continue", "+5"}, draw);
        for (int t = 0; t < gags::kTracks; ++t) {
            // The fill must be seen all the way to its end: nothing may sit on the bar.
            int first = 320, last = -1;
            for (int x = kX; x < kX + kW; ++x) {
                const u32 a = host::pixel(x, 49 + t * 18 - 1), b = empty[size_t(t) * 320 + x];
                int d = 0;
                for (int c = 0; c < 24; c += 8) d += std::abs(int(a >> c & 255) - int(b >> c & 255));
                if (d < 40) continue;
                first = std::min(first, x);
                last = std::max(last, x);
            }
            const int next = gags::kLevelExp[t][1], value = v.reward[t].orig + v.reward[t].earned;
            const float end = kX + 1 + (kW - 2) * float(value) / next;
            if (first > kX + 3 || std::fabs(last + 1 - end) > 3)
                fail("%s bar at %d/%d shows %d to %d, its fill ends at %.0f", theme::kTrackTitles[t], value, next, first,
                     last + 1, end);
        }
    }
    for (auto& r : v.reward) r.earned = 0, r.orig = 9999;
    v.reward[0].orig = 10250;
    v.rewardSent = true;
    scene("reward past the last gag", {"Continue", "250 to Go!"}, draw);
    p.shutdown();
}

// ---- shops ----
template <class Panel>
void shopScenes(const std::string& name) {
    Panel p;
    p.init();
    p.active_ = true;
    p.deadlineMs_ = 60000;
    for (int t = 0; t < 7; ++t) {
        p.profile_.experience[t] = t % 2 ? 10000 : 50;
        p.profile_.trackAccess[t] = t != 1 && t != 3;
    }
    p.profile_.maxCarry = 60;
    shop::Inventory inv{};
    inv[4][0] = 5;
    p.cart_.reset(inv, 30);
    const std::vector<std::string> need = {"Goofy's Gag Shop", "Done", "Cancel", "Heal", "Trap", "Sound", "Throw"};
    auto with = [&](std::vector<std::string> more) {
        for (const auto& n : need)
            if (n != "Done" && n != "Heal") more.push_back(n);
        return more;
    };
    auto draw = [&] {
        p.dirty_ = true;
        p.draw();
    };
    scene(name + " open", with({"30"}), draw);
    p.cart_.add(p.profile_, 4, 0);
    scene(name + " bought", with({"29"}), draw);
    p.selTrack_ = 3; // a locked track
    scene(name + " locked", with({"29"}), draw);
    p.cart_.money = 0;
    p.setNote("You need more jellybeans!", 0);
    scene(name + " note", with({"0", "You need more jellybeans!"}), draw);
    for (int t = 0; t < 7; ++t) p.profile_.trackAccess[t] = 1, p.profile_.experience[t] = 10000;
    scene(name + " all tracks", with({"0"}), draw);
    p.shutdown();
}

void clothes(net::Client& client) {
    TailorPanel t;
    t.init();
    t.active_ = true;
    t.deadlineMs_ = 20000;
    scene("tailor", {"Clothing Store", "Done", "Cancel", "Hurry! 0:20", "Shirts"}, [&] { t.draw(); });
    t.shutdown();

    ClosetPanel c;
    c.init();
    client.closet_.active = true;
    c.open(client, 0);
    scene("closet", {"Save", "Cancel"}, [&] { c.draw(); });
    c.shutdown();
}

void serviceClerks(net::Client& client) {
    ServiceClerkPanel p;
    p.init();
    p.client_ = &client;
    p.active_ = true;
    p.money_ = p.bank_ = 30;
    p.tank_ = 2;
    for (auto kind : {net::ClerkKind::Pet, net::ClerkKind::Kart, net::ClerkKind::Fisherman, net::ClerkKind::Party})
        for (int second : {60, 5}) {
            p.kind_ = kind;
            p.second_ = second;
            p.dirty_ = true;
            scene("clerk " + std::to_string(int(kind)) + " " + std::to_string(second),
                  {"Back", "Choose", second == 60 ? "1:00" : "0:05"}, [&] { p.draw(); });
        }
    p.kind_ = net::ClerkKind::Kart;
    p.page_ = ServiceClerkPanel::Page::ConfirmBuy;
    p.dirty_ = true;
    scene("clerk confirm", {"Buy this item? A: confirm, B: back", "Back"}, [&] { p.draw(); });
    p.page_ = ServiceClerkPanel::Page::Result;
    p.dirty_ = true;
    std::snprintf(p.message_, sizeof p.message_, "Done");
    scene("clerk result", {"OK"}, [&] { p.draw(); });
    p.shutdown();
}

// ---- quests ----
net::OwnQuests tasks(bool complete) {
    net::OwnQuests q;
    q.carryLimit = 4;
    for (const quest::QuestDef* d = quest::kQuests; q.count < 4; d += 37) {
        auto& e = q.quests[q.count++];
        e.questId = d->id;
        e.fromNpc = 1000;
        e.toNpc = 2001;
        e.reward = 101; // a laff boost
        e.progress = complete ? 0x7FFF : 0;
    }
    q.version = complete ? 2 : 1;
    return q;
}

void quests() {
    QuestPanel p;
    p.init();
    quest::Talk talk;
    talk.setLocal(1, "Toon");
    talk.setServerName("HQ Harry");
    talk.npcDoId_ = 5;
    talk.timer_ = 15;
    talk.phase_ = quest::Talk::Phase::TrackChoice;
    std::vector<std::string> names;
    for (int first : {0, 3}) {
        talk.numTracks_ = 4;
        for (int i = 0; i < 4; ++i) talk.tracks_[i] = int8_t(first + i);
        scene("track choice " + std::to_string(first), {theme::kTrackTitles[first], theme::kTrackTitles[first + 3], "Later"},
              [&] { p.drawTalk(talk); });
    }
    talk.phase_ = quest::Talk::Phase::QuestChoice;
    talk.numChoices_ = 3;
    for (int i = 0; i < 3; ++i) talk.choices_[i] = {u16(quest::kQuests[i * 37].id), 101, 2001};
    scene("quest choice", {"Cancel"}, [&] { p.drawTalk(talk); });
    talk.phase_ = quest::Talk::Phase::Pages;
    std::snprintf(talk.text_, sizeof talk.text_, "Welcome to Toontown!");
    talk.pages_[0] = talk.text_;
    talk.numPages_ = 1;
    scene("quest page", {"Welcome to Toontown!", "Done  (1/1)"}, [&] { p.drawTalk(talk); });
    p.shutdown();
}

// ---- the whole bottom screen ----
void screens() {
    static Ui u;
    if (!u.init()) {
        gScene = "ui";
        fail("Ui::init");
        return;
    }
    State s;
    Context c{};
    const Gags gags;
    u8 mixedAccess[7] = {1, 0, 1, 0, 1, 1, 0};
    u16 exp[7] = {20, 0, 500, 0, 10000, 200, 0};
    net::OwnStats stats;
    net::OwnBookStats book;
    net::OwnFish fish;
    groups::GroupsState board;
    net::OwnQuests open = tasks(false), done = tasks(true);
    C3D_RenderTarget target{};
    auto draw = [&] { u.draw(&target, s, c); };

    c.zoneMaxX = c.zoneMaxY = 100;
    s.tab = kTabToon;
    scene("toon tab offline", {"Body", "Shirt", "Shorts"}, draw);
    c.stats = &stats;
    c.toonName = "Flippy";
    c.maxCarry = 20;
    c.gagCount = gags.count;
    c.gagExp = exp;
    c.trackAccess = mixedAccess;
    c.book = &book;
    c.fish = &fish;
    c.groups = &board;
    c.quests = &open;
    scene("toon tab tasks", {"Flippy"}, draw);
    c.quests = &done;
    scene("toon tab tasks done", {"Flippy"}, draw);
    s.tab = kTabGags;
    scene("gags tab", {theme::kTrackTitles[3]}, draw);
    c.trackAccess = gags.access;
    c.gagExp = gags.exp;
    scene("gags tab all tracks", {theme::kTrackTitles[3], theme::kTrackTitles[2]}, draw);
    s.tab = kTabBook;
    scene("book tab", {"Shticker Book"}, draw);
    s.tab = kTabMap;
    scene("map tab", {}, draw);

    // SpeedChat: every menu at rest, and the emotes locked, focused and pressed.
    s.tab = kTabChat;
    u8 emotes[25] = {};
    u.setEmoteAccess(emotes);
    ChatMenu& chat = u.chat_;
    int emoteMenu = -1;
    for (int m = 0; m < sc::kNumMenus; ++m) {
        for (int i = 0; i < chat.numRows(m); ++i)
            if (chat.row(m, i).value == 65535 && chat.row(m, i).emote >= 0) emoteMenu = m;
        chat.enter(m, -1);
        scene("chat menu " + std::to_string(m), {}, draw);
    }
    if (emoteMenu < 0) fail("no emote menu");
    else {
        chat.enter(emoteMenu, 1);
        scene("chat emote focused", {}, draw);
        chat.focus_ = -1;
        chat.pressedRow_ = 1;
        scene("chat emote pressed", {}, draw);
    }
    chat.enter(0, -1); // the first row opens a submenu: read its arrow back at rest, focused and pressed
    for (int state = 0; state < 3; ++state) {
        chat.focus_ = state == 1 ? 0 : -1;
        chat.pressedRow_ = state == 2 ? 0 : -1;
        scene("chat arrow " + std::to_string(state), {}, draw);
        const int y = int(ChatMenu::kHeaderH + ChatMenu::kRowH * 0.5f);
        const u32 face = host::pixel(270, y);
        u32 arrow = face;
        for (int x = 271; x < 300; ++x)
            if (host::contrast(host::pixel(x, y), face) > host::contrast(arrow, face)) arrow = host::pixel(x, y);
        expectIcon("the submenu arrow", arrow, face);
    }

    // The Shticker Book.
    for (int d = 0; d < 4; ++d) {
        book.cogParts[d] = d == 2 ? 3 : 0x7FFFFFFF;
        book.cogMerits[d] = 20;
    }
    const u32 tiers[] = {net::kCogUnseen, net::kCogBattled, net::kCogDefeated, net::kCogComplete1, net::kCogComplete2};
    for (int i = 0; i < net::kNumCogs; ++i) {
        book.cogStatus[i] = tiers[i % 5];
        book.cogCount[i] = 7;
    }
    book.numSosCards = 0;
    for (const SosCardDef& def : kSosCards)
        if (book.numSosCards < 16) {
            bool seen = false;
            for (int i = 0; i < book.numSosCards; ++i) seen |= findSosCard(book.sosCards[i].npcId)->track == def.track;
            if (!seen) {
                auto& e = book.sosCards[book.numSosCards++];
                e.npcId = u16(def.npcId);
                e.count = 2;
            }
        }
    fish.tankCount = 2;
    book.numFishCollected = 2;
    u.hasMap_ = false;
    for (int page = 0; page < Book::kPageCount; ++page) {
        u.openBookPage(page);
        const auto title = std::string(u.book_.pages_[page]->title());
        auto header = title + " (" + std::to_string(page + 1) + "/" + std::to_string(Book::kPageCount) + ")";
        scene("book " + title, {header, "X"}, draw);
        if (page != Book::kPageCogs && page != Book::kPageDisguise) continue;
        BookDrawContext context;
        context.book = &book;
        for (int d = 0; d < 4; ++d) {
            u.book_.pages_[page]->handleInput(
                KEY_TOUCH, at(pad::book::kDeptX + d * pad::book::kDeptStep + 5, pad::book::kDeptY + 5), context);
            const int need = getNeededMerits(d, 0, 0);
            for (int merits : {0, need / 2, need}) {
                book.cogMerits[d] = u16(merits);
                scene("book " + title + " " + std::to_string(d) + " " + std::to_string(merits),
                      {"Bossbot", "Lawbot", "Cashbot", "Sellbot"}, draw);
            }
        }
    }
    for (int t : {1, 6}) { // Trap and Drop being trained
        book.trackProgressId = int8_t(t);
        c.trackAccess = mixedAccess;
        u.openBookPage(Book::kPageGags);
        scene("book gags training " + std::to_string(t), {"Training", "Not trained yet"}, draw);
    }
    for (net::OwnQuests* q : {&open, &done}) // one poster is tall enough for its reward line
        for (int n : {1, 2}) {
            net::OwnQuests some = *q;
            some.count = n;
            some.version = 10 + n;
            c.quests = &some;
            u.openBookPage(Book::kPageTasks);
            scene(std::string("book tasks ") + (q == &done ? "done " : "") + std::to_string(n), {}, draw);
            bool reward = false;
            for (const auto& l : host::labels()) reward |= l.text.find("Reward") != std::string::npos;
            if (!reward) fail("no reward line");
        }
    c.quests = &done;
    net::District districts[2]{};
    for (int i = 0; i < 2; ++i) {
        std::snprintf(districts[i].name, sizeof districts[i].name, "District %d", i);
        districts[i].active = true;
        districts[i].available = i == 0;
    }
    c.districts = districts;
    c.numDistricts = 2;
    u.openBookPage(Book::kPageOptions);
    scene("book options districts", {"Open", "Full"}, draw);
    s.stereo = false;
    s.highFrameRate = s.debugOverlay = true;
    s.lodBias = 1;
    u.openBookPage(Book::kPageOptions);
    scene("book options changed", {}, draw);

    u.openBookPage(Book::kPageGroups);
    board.managerId = 4722;
    board.hasBoard = true;
    board.selfId = c.selfId = 50;
    board.showEmpty = true;
    board.touch();
    scene("groups empty", {groups::kKindShort[0]}, draw);
    board.showEmpty = false;
    board.count = 1;
    groups::GroupView& g = board.groups[0];
    g.id = 1;
    g.leader = 40;
    g.hood = 2000;
    g.maxSize = 4;
    g.memberCount = 1;
    g.members[0] = 40;
    board.touch();
    scene("groups join", {groups::kJoin}, draw);
    g.maxSize = 1;
    board.touch();
    scene("groups full", {groups::kFull}, draw);
    g.maxSize = 4;
    g.leader = g.members[0] = 50;
    board.touch();
    scene("groups mine", {groups::kLeave}, draw);
    u.book_.pageGroups_.picker_ = true;
    for (int kind = 0; kind < 3; ++kind) {
        u.book_.pageGroups_.pickKind_ = kind;
        scene("groups picker " + std::to_string(kind), {groups::kBack}, draw);
    }
    u.book_.close();
}

// ---- top screen ----
void hud() {
    static Hud h;
    h.init();
    C3D_RenderTarget target{};
    HudValues v;
    v.online = true;
    v.timerSeconds = 20;
    auto draw = [&] { h.draw(&target, v); };
    scene("timer", {"20"}, draw, 400);
    for (int second : {5, 1, 0}) {
        v.timerSeconds = second;
        scene("timer low " + std::to_string(second), {std::to_string(second)}, draw, 400);
    }
    v.timerSeconds = -1;
    v.golfExit = true;
    scene("golf exit", {"Exit for Now"}, draw, 400);
    v.golfExit = false;
    FishingView f;
    f.result = FishingView::kFish;
    f.genus = 0;
    f.newEntry = true;
    f.revision = 1;
    std::snprintf(f.itemName, sizeof f.itemName, "Balloon Fish");
    std::snprintf(f.itemWeight, sizeof f.itemWeight, "1 lb. 2 oz.");
    std::snprintf(f.itemValue, sizeof f.itemValue, "Value: 5 jellybeans");
    v.fishing = &f;
    scene("new species", {"New Species!", "Balloon Fish"}, draw, 400);
    f.newRecord = true;
    f.revision = 2;
    scene("new record", {"New Record!"}, draw, 400);
}

void fishing() {
    FishingPanel p;
    p.init();
    FishingView v;
    v.beans = 30;
    v.practice = true;
    const std::pair<FishingView::Phase, const char*> phases[] = {{FishingView::kReady, "ready"},
                                                                 {FishingView::kCharging, "charging"},
                                                                 {FishingView::kCasting, "casting"}};
    for (const auto& phase : phases) {
        v.phase = phase.first;
        v.power = 0.8f;
        ++v.revision;
        scene(std::string("fishing ") + phase.second, {"Cast", "Exit"}, [&] { p.draw(v, 240); });
        int labels = 0;
        for (const auto& l : host::labels()) labels += !l.backing;
        if (labels < 5) fail("only %d labels", labels);
    }
    v.phase = FishingView::kResult;
    v.result = FishingView::kFish;
    std::snprintf(v.itemName, sizeof v.itemName, "Balloon Fish");
    ++v.revision;
    scene("fishing result", {"Balloon Fish", "Cast"}, [&] { p.draw(v, 240); });
    p.shutdown();
}

void makeAToon() {
    static FrontEnd f;
    f.textBuf_ = C2D_TextBufNew(512);
    f.screen_ = FrontScreen::Make;
    const FrontEnd::Button bar{100, 100, 120, 40};
    for (bool pressed : {false, true}) {
        f.touching_ = pressed;
        f.lastTouch_ = at(110, 110);
        scene(pressed ? "shuffle pressed" : "shuffle", {"Shuffle"}, [&] {
            theme::sky();
            f.button(bar, "Shuffle");
        });
    }
    f.screen_ = FrontScreen::Pick;
    f.touching_ = false;
    for (const char* label : {"Delete", "Play"})
        scene(std::string("pill ") + label, {label}, [&] {
            theme::sky();
            f.button(bar, label);
        });
    scene("pill off", {"Play"}, [&] { f.button(bar, "Play", false, false); });
    scene("pill chosen", {"Play"}, [&] { f.button(bar, "Play", true); });
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    host::setRoot(argv[1]);
    if (argc > 2) gPictures = argv[2];
    if (!render::loadUiFont()) return 2;
    theme::initControls();
    static net::Client client;
    battle();
    rewards();
    shopScenes<ShopPanel>("gag shop");
    shopScenes<MinigamePurchasePanel>("minigame shop");
    clothes(client);
    serviceClerks(client);
    quests();
    screens();
    hud();
    fishing();
    makeAToon();
    std::pair<std::string, double> worst{"", 99};
    for (const auto& l : gLowest)
        if (l.second < worst.second) worst = l;
    std::printf("contrast: %d labels in %d pictures, lowest %.2f:1 (%s), %d failures\n", gChecked, gScenes, worst.second,
                worst.first.c_str(), gFailures);
    std::fflush(stdout);
    std::_Exit(gFailures || !gChecked); // the statics hold host stand-ins that nothing may free
}
