// Exercise the movie builder and dispatch loop with a silent effect sink.
// Link with battle_camera.cpp, -ffunction-sections and section garbage collection.
#include <cassert>
#include <cstring>
#include <initializer_list>
#include "audio/audio.h"
#define private public
#include "world/battle.h"
#undef private

namespace {
unsigned cancelled;
bool previewBusy;
}

namespace tt::world {
class BattleFx {
public:
    unsigned requests = 0, attacks = 0, hits = 0, misses = 0;
    void reset() { audio::cancelPreparedSfx(); }
    void prepareCue(const char* name) {
        assert(!strcmp(name, "toon_hit"));
        if (!previewBusy) ++requests;
    }
    void onAttack(uint32_t, uint32_t, int track, int, uint32_t, uint32_t, uint32_t, const Battle*) {
        if (track < 0) ++attacks;
    }
    void onHit(uint32_t, uint32_t, int track, int, int, bool miss, const Battle*) {
        if (track >= 0) return;
        if (miss) ++misses;
        else ++hits;
    }
    void onHeal(uint32_t, uint32_t, int) {}
    void onDie(uint32_t, uint32_t) {}
    BattleFx& movies() { return *this; }
    float getLureOffset(uint32_t) { return 0; }
};
}

#include "world/battle.cpp"
void tt::log::write(const char*, ...) {}
bool tt::audio::canPrepareSfx() { return !previewBusy; }
bool tt::audio::preparedSfx(const char*, bool*) { return canPrepareSfx(); }
void tt::audio::cancelPreparedSfx() { ++cancelled; }
const char* tt::net::Client::avatarName(uint32_t) const { return "Test"; }

using namespace tt;
static net::Client client;

// Match the first round in four_cogs.py. One Sound gag, four replies.
static void startRound(world::Battle& b, world::BattleFx& fx, uint32_t start, bool miss = false) {
    net::Battle nb{};
    auto& m = nb.movie;
    m.active = true;
    m.numToons = 1;
    m.toons[0] = 1;
    b.toons_[0].used = b.toons_[0].isToon = true;
    b.toons_[0].doId = 1;
    m.numSuits = 4;
    const char* codes[] = {"f", "cc", "sc", "bf"};
    for (int i = 0; i < 4; ++i) {
        m.suits[i] = b.suits_[i].doId = i + 2;
        b.suits_[i].used = true;
        strcpy(b.suits_[i].cogCode, codes[i]);
        m.toonAttacks[i].toonIdx = -1;
        auto& reply = m.suitAttacks[i];
        reply.suitIdx = i;
        reply.numHp = 1;
        reply.hp[0] = miss ? 0 : 1;
    }
    m.toonAttacks[0] = {0, 3, 1, -1, {6, 6, 6, 6}, 4, 0, 0, 0, 0};
    b.setFx(&fx);
    b.startMovie(client, nb, start);
    assert(b.numFx_ == 17 && b.numMovieSteps() == 5 && b.movieEndMs_ - start == 29678);
}

static void clipOnTie(unsigned hz) {
    // The Flunky throws at 3170 ms. The Toon takes damage 140 ms later.
    // CogAttacks consumes the single preview after Battle::runFx that frame.
    world::Battle battle;
    world::BattleFx fx;
    battle.setFx(&fx);
    battle.startMovie(client, {}, 0);
    battle.addFx(3310, world::Battle::kFxHit, 1, 2, 1, -1);
    previewBusy = true;
    for (unsigned frame = 3 * hz; frame * 1000 / hz < 3310; ++frame) {
        const unsigned ms = frame * 1000 / hz;
        battle.runFx(ms);
        assert(fx.requests == unsigned(!previewBusy) && !fx.hits);
        if (ms >= 3170) previewBusy = false;
    }
    battle.runFx(3310);
    assert(fx.requests == 1 && fx.hits == 1);
}

int main() {
    clipOnTie(30);
    clipOnTie(60);
    // Sound starts at 300 and lasts 3500. PoundKey's impact follows 2710 ms later.
    constexpr uint32_t hit = 300 + 3500 + 2710;
    for (unsigned hz : {30u, 60u}) {
        world::Battle b;
        world::BattleFx fx;
        const uint32_t start = UINT32_MAX - 6400; // wrap between the hint and the hit
        startRound(b, fx, start);
        for (unsigned frame = 0; frame * 1000 / hz < hit; ++frame) {
            const uint32_t elapsed = frame * 1000 / hz;
            b.runFx(start + elapsed);
            assert(fx.requests == (elapsed >= hit - 300) && !fx.hits);
        }
        assert(fx.attacks == 1);
        b.runFx(start + hit);
        assert(fx.hits == 1 && fx.requests == 1);
        b.runFx(start + 29678); // catch up without queuing overdue reads
        assert(fx.attacks == 4 && fx.hits == 4 && fx.requests == 1);
        b.leave(client, false);
        assert(!cancelled);
    }
    world::Battle b;
    world::BattleFx fx;
    startRound(b, fx, 0, true);
    for (unsigned ms = 0; ms < 29678; ms += 16) b.runFx(ms);
    assert(!fx.requests && !fx.hits && fx.misses == 4);
    startRound(b, fx, 30000);
    b.runFx(30000 + hit - 200);
    assert(fx.requests == 1);
    startRound(b, fx, 40000); // a replacement movie discards the old hint
    assert(cancelled == 1);
    b.runFx(40000 + hit - 150);
    b.leave(client, false);
    assert(cancelled == 2 && fx.requests == 2 && !fx.hits);
    for (auto state : {net::BattleStateId::WaitForInput, net::BattleStateId::Reward}) {
        const unsigned before = cancelled;
        startRound(b, fx, 50000);
        b.runFx(50000 + hit - 100);
        net::Battle nb{};
        nb.state = state;
        b.onState(client, nb, 50000 + hit - 50);
        b.leave(client, false);
        assert(cancelled == before + 1 && !fx.hits);
    }
    // A late update with no useful lead goes directly to the normal hit.
    startRound(b, fx, 60000);
    b.runFx(60000 + hit - 66);
    b.runFx(60000 + hit);
    assert(fx.requests == 4 && fx.hits == 1);

    // A group hit shares a single hint even if one actor has left the scene.
    b.startMovie(client, {}, 69600);
    b.addFx(400, world::Battle::kFxHit, 1, 2, 1, -1);
    b.addFx(400, world::Battle::kFxHit, 99, 2, 1, -1);
    b.runFx(69800);
    b.runFx(69900);
    assert(fx.requests == 5 && fx.hits == 1);
    b.runFx(70000);
    b.leave(client, false);
    assert(fx.requests == 5 && fx.hits == 3 && cancelled == 4);
}
