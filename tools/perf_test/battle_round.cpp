// Real client fields and battle state machine. Only the transport and FX are silent.
#include <cassert>
#include <cstdio>
#include "audio/audio.h"
#define private public
#include "world/battle.h"
#undef private
#include "net/connection.h"
#include "net/msg_types.h"

namespace tt::world {
class BattleFx {
public:
    void reset() {}
    void prepareCue(const char*) {}
    void onAttack(uint32_t, uint32_t, int, int, uint32_t, uint32_t, uint32_t, const Battle*) {}
    void onHit(uint32_t, uint32_t, int, int, int, bool, const Battle*) {}
    void onHeal(uint32_t, uint32_t, int) {}
    void onDie(uint32_t, uint32_t) {}
    BattleFx& movies() { return *this; }
    float getLureOffset(uint32_t) { return 0; }
};
}
#include "world/battle.cpp"
#include "ui/battle_target.h"
bool tt::audio::canPrepareSfx() { return true; }
bool tt::audio::preparedSfx(const char*, bool*) { return canPrepareSfx(); }
void tt::audio::cancelPreparedSfx() {}

using namespace tt;
namespace field = tt::dc::DistributedBattle;
using Phase = world::BattlePhase;
using Action = world::BattleAction;

struct Wire : net::Transport {
    void connect(const char*, uint16_t) override {}
    void disconnect() override {}
    Status status() const override { return Status::Connected; }
    uint32_t session() const override { return 1; }
    const char* lastError() const override { return ""; }
    int recvMessage(uint8_t*, uint32_t) override { return 0; }
    void setHeartbeat(bool) override {}

    bool busy = false;
    int sent = 0;
    uint16_t last = 0;
    bool sendMessage(const uint8_t* msg, uint32_t size) override {
        if (busy) return false;
        net::DatagramReader r(msg, size);
        assert(r.u16() == net::msg::CLIENT_OBJECT_SET_FIELD && r.u32() == 99);
        last = r.u16();
        assert(r.ok());
        ++sent;
        return true;
    }
};

static net::Client client;
static Wire wire;
static world::Battle battle;
static net::Battle& nb = client.battles_[0];

template<class F>
static void receive(uint16_t id, F write) {
    uint8_t bytes[512];
    net::DatagramWriter w(bytes, sizeof bytes);
    write(w);
    net::DatagramReader r(bytes, w.size());
    assert(w.ok() && client.applyBattleField(nb, r, id, true));
    assert(r.ok() && !r.remaining());
}

static void state(const char* name, uint32_t now) {
    client.now_ = now;
    receive(field::k_setState, [=](auto& w) { w.string(name); w.i16(0); });
}

static void tick(uint32_t now) {
    client.now_ = now;
    battle.update(client, now, 0.033f, {});
}

static void start(uint32_t now) {
    wire = {};
    client.transport_ = &wire;
    client.state_ = net::State::InZone;
    client.avatarId_ = 101;
    client.ownStats_.hp = 15;
    nb = {};
    nb.active = true;
    nb.doId = 99;
    battle.reset();
    receive(field::k_setMembers, [](auto& w) {
        w.u16(16);
        for (int i = 1; i <= 4; ++i) w.u32(i);
        w.string(""); w.string(""); w.string("0123"); w.string(""); w.string("9999");
        w.u16(8); w.u32(101); w.u32(102);
        w.string(""); w.string(""); w.string("01"); w.string(""); w.i16(0);
    });
    state("WaitForInput", now);
    tick(now);
    assert(battle.phase() == Phase::Input && battle.numSuitPoses() == 4 && battle.numToonPoses() == 2);
}

static void slowPeer() {
    // DistributedBattleBaseAI.movieDone restarts the five second watchdog
    // with every message, including a duplicate from the first responder.
    const uint32_t now = UINT32_MAX - 800;
    start(now);
    state("PlayMovie", now);
    tick(now);
    wire.busy = true;
    tick(now + 400);
    assert(!wire.sent);
    wire.busy = false;
    tick(now + 500);
    assert(wire.sent == 1 && wire.last == field::k_movieDone);
    tick(now + 1500);
    assert(wire.sent == 2);
    for (unsigned i = 2; i < 10; ++i) tick(now + 500 + i * 1000);
    assert(wire.sent == 2);
    state("WaitForInput", now + 11000);
    tick(now + 11000);
    assert(battle.phase() == Phase::Input);
    state("PlayMovie", now + 12000);
    tick(now + 12000);
    tick(now + 12500);
    assert(wire.sent == 3);
    state("WaitForJoin", now + 12600);
    tick(now + 13600);
    assert(wire.sent == 3);
}

static void lateCogs() {
    // Spawn in battle, then resume walking before the first endpoints.
    // A walker needs its graph even with only a fallback cell.
    assert(!world::needsSuitGraph(3, 0, false));
    assert(world::needsSuitGraph(1, 0, false));
    assert(world::needsSuitGraph(3, 0, true));
    assert(world::needsSuitGraph(3, 300, false));
    assert(world::needsSuitGraph(1, 300, true));
    // setMembers can arrive before the street or adjacent room actors.
    start(1000);
    for (int i = 1; i <= 4; ++i) assert(!battle.actorCogCode(i)[0]);
    auto& street = client.suits_[0];
    street.active = street.hasDna = true;
    street.doId = 1;
    strcpy(street.name, "f");
    auto& room = client.levelSuits_[0];
    room.active = room.hasDna = true;
    room.doId = 4;
    strcpy(room.name, "tbc");
    tick(1100);
    assert(!strcmp(battle.actorCogCode(1), "f") && battle.actorHeight(1) == 4.88f);
    assert(!strcmp(battle.actorCogCode(4), "tbc") && battle.actorHeight(4) == 9.34f);
    assert(!battle.actorCogCode(2)[0] && !battle.actorCogCode(3)[0]);
    street.active = room.active = false;
}

static void chosen(int localTrack, int otherTrack) {
    receive(field::k_setChosenToonAttacks, [=](auto& w) {
        w.u16(8); w.u32(102); w.u32(101);
        w.u16(4); w.i16(otherTrack); w.i16(localTrack);
        w.u16(4); w.i16(-1); w.i16(0);
        w.u16(8); w.i32(-1); w.i32(102);
    });
}

static void healerRetry() {
    start(2000);
    const uint32_t deadline = battle.inputEndMs_;
    battle.perform(client, {Action::Attack, world::kTrackHeal, 0, 101}, 2010);
    assert(wire.sent == 0);
    battle.perform(client, {Action::Attack, world::kTrackHeal, 1, 0}, 2020);
    chosen(-2, -1);
    tick(2030);
    assert(battle.phase() == Phase::Input && battle.inputEndMs_ == deadline);
    battle.perform(client, {Action::Attack, world::kTrackHeal, 0, 102}, 2040);
    chosen(-2, 4);
    tick(2050);
    assert(battle.phase() == Phase::Chosen && wire.sent == 2);
    chosen(0, 4);
    tick(2060);
    chosen(-2, -1);
    tick(2070);
    assert(battle.phase() == Phase::Input && battle.inputEndMs_ == deadline);
}

static void healer() {
    start(1000);
    battle.perform(client, {Action::Attack, world::kTrackHeal, 0, 102}, 1100);
    assert(battle.phase() == Phase::Chosen && wire.sent == 1 && wire.last == field::k_requestAttack);
    chosen(0, -2); // A peer's UN_ATTACK must not reset us.
    tick(1200);
    assert(battle.phase() == Phase::Chosen);

    // A Toon-Up target runs away. The server sends UN_ATTACK to the healer.
    receive(field::k_setMembers, [](auto& w) {
        w.u16(4); w.u32(1);
        w.string(""); w.string(""); w.string("0"); w.string(""); w.string("9");
        w.u16(8); w.u32(101); w.u32(102);
        w.string(""); w.string(""); w.string("0"); w.string("1"); w.i16(0);
    });
    chosen(-2, -1);
    tick(1300);
    assert(battle.phase() == Phase::Input);
    battle.perform(client, {Action::Attack, world::kTrackHeal, 1, 0}, 1400);
    assert(battle.phase() == Phase::Input && wire.sent == 1);
    battle.perform(client, {Action::Attack, world::kTrackThrow, 0, 1}, 1500);
    tick(1600);
    chosen(-2, -1); // Peers can repeat the old list before our replacement is processed.
    tick(1700);
    assert(battle.phase() == Phase::Chosen && wire.sent == 2);
    chosen(world::kTrackThrow, -1);
    tick(1800);
    assert(battle.phase() == Phase::Chosen && wire.sent == 2);
}

static void busyQueue() {
    start(100);
    wire.busy = true;
    const uint32_t end = battle.inputEndMs_;
    tick(end);
    assert(battle.phase() == Phase::Input && !wire.sent);
    wire.busy = false;
    tick(end + 16);
    assert(battle.phase() == Phase::Chosen && wire.sent == 1 && wire.last == field::k_timeout);
    tick(end + 33);
    assert(wire.sent == 1);

    start(500);
    wire.busy = true;
    battle.adjustPending_ = true;
    battle.adjustDoneAtMs_ = 600;
    battle.suits_[1].joinPending = battle.toons_[1].joinPending = true;
    battle.suits_[1].joinAtMs = battle.toons_[1].joinAtMs = 650;
    tick(650);
    assert(!wire.sent && battle.adjustPending_);
    wire.busy = false;
    tick(667);
    assert(!battle.adjustPending_ && wire.sent == 3 && wire.last == field::k_joinDone);
    tick(683);
    assert(wire.sent == 3);
}

static void changingTargets() {
    start(1000);
    world::BattleView view{};
    ui::BattleTarget target;
    battle.fillView(client, 1000, &view);
    assert(!target.matches(view, 0));
    target.show(view);
    assert(target.selected() == 1);
    target.select(view, 3);
    assert(target.selected() == 4);

    // Two Cogs leave. The reticle follows Cog 4, but its new button
    // cannot be activated by a press on the old second card.
    nb.numSuits = 2;
    nb.suits[1] = 4;
    nb.suitsActive = 3;
    battle.fillView(client, 1100, &view);
    assert(target.slot(view) == 1 && !target.matches(view, 1));
    assert(!target.matches(view, -1) && !target.matches(view, 3));
    target.show(view);
    assert(target.selected() == 4 && target.matches(view, 1));

    nb.suits[1] = 5;
    battle.fillView(client, 1200, &view);
    target.select(view, 1);
    assert(target.selected() == 4 && !target.matches(view, 1));
    assert(view.cogs[target.slot(view)].doId != target.selected());
    battle.perform(client, {Action::Fire, 0, 0, 4}, 1200);
    battle.perform(client, {Action::Attack, world::kTrackThrow, 0, 4}, 1200);
    assert(!wire.sent && battle.phase() == Phase::Input);
    target.show(view);
    assert(target.selected() == 1);
    nb.suitsActive = 2;
    battle.fillView(client, 1300, &view);
    target.show(view);
    assert(!target.matches(view, 0) && target.selected() == 5);
    battle.perform(client, {Action::Attack, world::kTrackThrow, 0, 1}, 1300);
    assert(!wire.sent);
    battle.perform(client, {Action::Attack, world::kTrackThrow, 0, 5}, 1300);
    assert(wire.sent == 1 && battle.phase() == Phase::Chosen);
    nb.suitsActive = 0;
    battle.fillView(client, 1400, &view);
    target.show(view);
    assert(!target.selected() && target.slot(view) == -1);

    start(1500);
    battle.perform(client, {Action::Attack, world::kTrackSound, 0, 0}, 1500);
    assert(wire.sent == 1 && battle.phase() == Phase::Chosen);
    start(1600);
    battle.perform(client, {Action::Fire, 0, 0, 3}, 1600);
    assert(wire.sent == 1 && battle.phase() == Phase::Chosen);
}

int main() {
    changingTargets();
    busyQueue();
    healerRetry();
    healer();
    lateCogs();
    slowPeer();
    puts("Battle round checks passed");
}
