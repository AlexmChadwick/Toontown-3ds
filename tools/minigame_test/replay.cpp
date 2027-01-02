// Exercise production network parsing, game updates and outgoing DC payloads.
// Only the device, rendering, assets and transport are replaced.
#include <cassert>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <cstring>
#define private public
#include "game/pairing_game.h"
#include "game/cannon_game.h"
#include "game/ring_game.h"
#include "game/target_game.h"
#include "game/ice_game.h"
#include "game/race_game.h"
#include "game/maze_game.h"
#include "game/pattern_game.h"
#include "game/vine_game.h"
#include "game/tug_game.h"
#include "game/diving_game.h"
#include "game/cog_thief_game.h"
#undef private
#include "net/dc_generated.h"
#include "net/msg_types.h"

using namespace tt;
using namespace tt::net;
struct Message {
    uint16_t field;
    uint32_t size;
    uint8_t payload[64];
};
#include "messages.inc"

struct Wire : Transport {
    void connect(const char*, uint16_t) override {}
    void disconnect() override {}
    Status status() const override { return Status::Connected; }
    uint32_t session() const override { return 1; }
    const char* lastError() const override { return ""; }
    void setHeartbeat(bool) override {}
    int recvMessage(uint8_t*, uint32_t) override { return 0; }
    bool sendMessage(const uint8_t* body, uint32_t len) override {
        if (blocked || count == blockAfter) return false;
        assert(len <= sizeof(bytes));
        memcpy(bytes, body, len);
        size = len;
        ++count;
        return true;
    }
    DatagramReader last(uint16_t field) const {
        DatagramReader r(bytes, size);
        assert(r.u16() == msg::CLIENT_OBJECT_SET_FIELD && r.u32() == 1001);
        const auto actual = r.u16();
        if (actual != field) std::fprintf(stderr, "After %d sends expected field %u, got %u\n",
                                          count, unsigned(field), unsigned(actual));
        assert(actual == field);
        return r;
    }
    bool blocked = false;
    int blockAfter = -1;
    int count = 0;
    uint32_t size = 0;
    uint8_t bytes[128] = {};
};

struct Round {
    Wire wire;
    Client client{};
    Minigame& mg = client.minigame_;
    explicit Round(int players = 2) {
        client.transport_ = &wire;
        client.avatarId_ = 42;
        mg.active = mg.started = true;
        mg.gameStartMs = 1000;
        mg.doId = 1001;
        mg.trolleyZone = 2000;
        mg.numParticipants = players;
        for (int i = 0; i < players; ++i) mg.participants[i] = 42 + i;
    }
    void receive(const Message& msg) {
        DatagramReader r(msg.payload, msg.size);
        assert(client.applyMinigameField(mg, r, msg.field, true));
        assert(r.ok() && r.remaining() == 0);
    }
};

static void pairing() {
    Round r;
    game::PairingGame g;
    g.init(r.client, 0, false);
    g.update(r.client, {}, KEY_A, .01f, 1100);
    assert(r.wire.last(dc::DistributedPairingGame::k_openCardRequest).i16() == 0);
    r.receive(peerOther);
    g.update(r.client, {}, KEY_DRIGHT | KEY_A, .01f, 1200);
    assert(r.wire.count == 1 && g.pendingCard_ == 0);
    r.receive(peerWins);
    g.update(r.client, {}, KEY_A, .01f, 1300);
    assert(r.wire.count == 2 && g.flips_ == 2);
    assert(r.wire.last(dc::DistributedPairingGame::k_openCardRequest).i16() == 1);
    r.receive(localFlip);
    g.update(r.client, {}, KEY_A, .01f, 1400);
    assert(g.flips_ == 3 && g.pendingCard_ == -1 && r.wire.count == 2);
}

static void memoryGlow() {
    Round r;
    game::PairingGame g;
    render::Renderer renderer;
    g.init(r.client, 0, false);
    g.update(r.client, {}, KEY_A, .01f, 1499);
    g.draw(renderer);
    auto first = r.wire.last(dc::DistributedPairingGame::k_openCardRequest);
    assert(first.i16() == 0 && first.i16() == 0 && renderer.glowDraws == 1 && renderer.glowY == 0);
    r.receive(peerWins);
    g.update(r.client, {}, KEY_DRIGHT | KEY_A, .01f, 1500);
    g.draw(renderer);
    auto next = r.wire.last(dc::DistributedPairingGame::k_openCardRequest);
    assert(next.i16() == 1 && next.i16() == 8 && renderer.glowDraws == 2);
    assert(renderer.glowY == (g.totalCards_ <= 32 ? 5 : 4));
    g.update(r.client, {}, 0, .01f, 2000);
    g.draw(renderer);
    assert(renderer.glowDraws == 3 && g.glowCard_ == 16 && r.wire.count == 2);
}

static void cannon() {
    Round r;
    game::CannonGame g;
    g.init(r.client, 100, false);
    g.towerPos_ = {-6, 28, 0};
    g.angle_ = 72;
    g.update(r.client, {}, KEY_A, .01f, 62000);
    assert(r.wire.count == 1 && r.wire.last(dc::DistributedCannonGame::k_setCannonLit).i32() == 0);
    r.receive(peerShot);
    g.update(r.client, {}, KEY_A, .01f, 62200);
    assert(r.wire.count == 1 && !g.toonRunning());
    r.receive(localShot);
    r.wire.blocked = true;
    g.update(r.client, {}, 0, .01f, 62500);
    assert(g.toonRunning() && g.reportPending_);
    r.wire.blocked = false;
    g.update(r.client, {}, 0, .01f, 62510);
    auto report = r.wire.last(dc::DistributedCannonGame::k_setToonWillLandInWater);
    const int impact = report.i32();
    assert(impact == 6125 + std::lround(g.flight_.timeOfImpact * 100));
    r.receive(water);
    assert(r.mg.cannonLandedAv == 42 && std::lround(r.mg.cannonLandTime * 100) == impact);
    assert(report.remaining() == 0);
    g.update(r.client, {}, 0, .01f, 69000);
    assert(g.isDone() && r.wire.count == 2);
}

static void ring() {
    Round r(4);
    game::RingGame g;
    g.init(r.client, 0, false);
    r.wire.blocked = true;
    g.update(r.client, {}, 0, 0, 53000);
    assert(!g.isDone());
    r.wire.blocked = false;
    g.update(r.client, {}, 0, 0, 53100);
    assert(g.isDone() && r.wire.count == 16 && !strstr(g.line(1), "earned"));
    r.receive(ringMiss);
    for (int i = 1; i < 16; ++i) r.receive(ringClear);
    Event ev;
    while (r.client.pollEvent(ev)) {
        assert(ev.type == EventType::RingGroupResults);
        g.groupResult(uint8_t(ev.arg));
    }
    assert(!strcmp(g.line(1), "Team clears: 15 / 16"));
}

static void land(game::TargetGame& g, Round& r, float x, float y) {
    g.flight_.mode = targetgame::FlightMode::Bouncing;
    g.flight_.x = x;
    g.flight_.y = y;
    g.flight_.z = .1f;
    g.flight_.zVel = -1;
    g.update(r.client, {}, 0, .01f, 2200);
    assert(g.flightMode() == targetgame::FlightMode::Landed);
}

static void target() {
    Round r;
    game::TargetGame g;
    g.prepare("", r.mg);
    g.update(r.client, {}, KEY_A, .01f, 1100);
    assert(!g.fieldReady() && g.flightMode() == targetgame::FlightMode::Aim);
    auto check = [&](Message zone, Message seed, Message score, const float* center) {
        r.receive(zone);
        r.receive(seed);
        g.prepare("", r.mg);
        assert(g.fieldReady());
        const auto& t = g.targets_[0];
        assert(std::abs(t.x - center[0]) < .001f && std::abs(t.y - center[1]) < .001f);
        r.receive(score);
        assert(r.mg.targetSingleScore == t.value);
        g.nextRound();
        g.prepare("", r.mg);
        assert(g.round() == 2);
        g.shutdown();
    };
    check(zone0, seed0, score0, center0);
    check(zone1234, seed1234, score1234, center1234);

    r.receive(zone0);
    r.receive(seed0);
    g.prepare("", r.mg);
    Event ev;
    while (r.client.pollEvent(ev)) {}
    land(g, r, 78.1f, 726.8f);
    assert(g.score() == 0);
    r.receive(boundaryScore);
    Message peer = score0;
    peer.payload[2] = 43;
    r.receive(peer);
    while (r.client.pollEvent(ev)) {
        assert(ev.type == EventType::TargetSingleScore);
        g.onScore(ev, r.client.avatarId());
    }
    assert(g.score() == 10 && strstr(g.line(2), "Best: 10"));
    g.nextRound();
    assert(strstr(g.line(2), "Best: 10"));
    land(g, r, 0, 15);
    assert(g.score() == 10 && strstr(g.line(2), "Best: 10"));
}

static void targetRetries() {
    namespace target = dc::DistributedTargetGame;
    for (int limit : {0, 1}) {
        Round r;
        r.receive(seed0);
        game::TargetGame g;
        g.prepare("", r.mg);
        r.wire.blockAfter = limit;
        land(g, r, 78.1f, 726.8f);
        assert(!g.isDone() && r.wire.count == limit);
        r.wire.blockAfter = 1;
        g.update(r.client, {}, 0, .01f, 2300);
        assert(!g.isDone() && r.wire.count == 1);
        auto score = r.wire.last(target::k_setScore);
        assert(score.i32() == 78 && score.i32() == 726 && !score.remaining());
        r.wire.blockAfter = -1;
        g.update(r.client, {}, 0, .01f, 2400);
        g.update(r.client, {}, 0, .01f, 2500);
        assert(g.isDone() && r.wire.count == 2);
        assert(!r.wire.last(target::k_setPlayerDone).remaining());
        g.nextRound();
        land(g, r, 0, 15);
        assert(g.isDone() && r.wire.count == 4);
    }
}

static void tug() {
    namespace tug = dc::DistributedTugOfWarGame;
    for (int slot : {0, 1}) {
        Round r;
        r.client.avatarId_ += slot;
        game::TugGame g;
        g.init(r.client, 1000, false);
        g.update(r.client, {}, 0, 0, 1100);
        assert(!r.wire.count);
        r.receive(teams);
        g.update(r.client, {}, 0, 0, 1200);
        assert(r.wire.last(tug::k_reportPlayerReady).u8() == 1 - slot);
        game::MinigamePlayer peer;
        assert(g.playerPose(1 - slot, peer) && peer.x == (slot ? 6 : -6));
        assert(g.cogs(nullptr, 1) == 0);
        r.receive(tugGo);
        g.update(r.client, {}, 0, 0, 1300);
        g.update(r.client, {}, KEY_B, .01f, 1310); // wrong first
        g.update(r.client, {}, KEY_DLEFT, .01f, 1320);
        g.update(r.client, {}, KEY_A, .01f, 1330); // alias of Left
        assert(g.tracker_.rate() == 0 && g.tracker_.expected() == 1);
        g.update(r.client, {}, 0, .01f, 1400);
        assert(g.tracker_.rate() == 1);
        g.update(r.client, {}, 0, .01f, 1550);
        auto force = r.wire.last(tug::k_reportCurrentKeyRate);
        assert(force.u32() == 1 && force.i16() > 0);
        g.update(r.client, {}, KEY_DRIGHT, .01f, 1560);
        g.update(r.client, {}, KEY_B, .01f, 1570);
        g.update(r.client, {}, 0, .01f, 1600);
        assert(g.tracker_.rate() == 2 && g.tracker_.expected() == 0);
        r.receive(rightFalls);
        g.update(r.client, {}, 0, .01f, 1600);
        assert(r.wire.last(tug::k_reportEndOfContest).u8() == 1 && !g.isDone());
        r.receive(leftWins);
        g.update(r.client, {}, 0, .01f, 1700);
        assert(g.isDone() && strstr(g.line(0), slot ? "won" : "lost"));
    }
    Round reversed;
    reversed.receive(teams);
    reversed.receive({tug::k_sendGoSignal, 4, {2, 0, 1, 0}});
    game::TugGame reverse;
    reverse.init(reversed.client, 1000, false);
    reverse.update(reversed.client, {}, 0, 0, 1000);
    reverse.update(reversed.client, {}, KEY_A, 0, 1010);
    assert(reverse.tracker_.expected() == 1);
    reverse.update(reversed.client, {}, KEY_B, 0, 1020);
    reverse.update(reversed.client, {}, 0, 0, 1100);
    assert(reverse.tracker_.rate() == 1 && reverse.tracker_.expected() == 0);
    reverse.update(reversed.client, {}, 0, 0, 2100);
    assert(reverse.tracker_.rate() == 0);
    for (int n : {3, 4}) {
        for (int slot = 0; slot < n; ++slot) {
            Round round(n);
            round.client.avatarId_ += slot;
            round.receive(teams);
            game::TugGame game;
            game.init(round.client, 1000, false);
            game.update(round.client, {}, 0, 0, 1100);
            auto side = round.wire.last(tug::k_reportPlayerReady).u8();
            assert(side == (n == 3 ? sides3 : sides4)[slot]);
        }
    }
    Round r(1);
    game::TugGame g;
    r.receive(versusCog);
    g.init(r.client, 1000, false);
    g.update(r.client, {}, 0, 0, 1100);
    game::MinigameCog suit;
    assert(r.wire.last(tug::k_reportPlayerReady).u8() == 0 && g.cogs(&suit, 1) == 1);
}

static void dive() {
    namespace dive = dc::DistributedDivingGame;
    for (int n = 1; n <= 4; ++n) {
        Round r(n);
        game::DivingGame g;
        g.init(r.client, 1000, false);
        assert(g.chestCount_ == n && g.chests_[n-1].x == -15 + 10 * (n-1));
    }
    Round r;
    game::DivingGame g;
    g.init(r.client, 1000, false);
    g.crabs_[0].requested = true;
    auto deliver = [&]() {
        Event ev;
        while (r.client.pollEvent(ev)) g.onServer(ev, r.client);
    };
    g.swimmer_.x = -15;
    g.swimmer_.z = -36;
    g.update(r.client, {}, 0, 0, 1000);
    g.update(r.client, {}, 0, 0, 1020);
    assert(r.wire.count == 1 && r.wire.last(dive::k_pickupTreasure).u32() == 0);
    assert(!g.swimmer_.hasTreasure);
    r.receive(grab);
    r.receive(peerGrab);
    deliver();
    assert(g.swimmer_.hasTreasure && g.chests_[1].owner == 43);
    r.receive(peerRecover);
    deliver();
    assert(g.chests_[1].x == 7 && !g.chests_[1].owner && g.chests_[0].owner == 42);
    g.swimmer_.x = 0;
    g.swimmer_.z = 25;
    g.spawnFish({EventType::DivingFishSpawn, uint16_t(-790), 4 << 16}, r.client, 1100);
    g.update(r.client, {}, 0, 0, 1100);
    auto fish = r.wire.last(dive::k_handleFishCollision);
    assert(fish.u32() == 42 && !fish.u32() && !fish.u32());
    auto status = fish.blob();
    assert(status.len == 8 && !memcmp(status.data, "treasure", 8));
    r.receive(drop);
    r.receive(fishHit);
    deliver();
    assert(!g.swimmer_.hasTreasure && g.swimmer_.freezeTimer == 3 && !g.chests_[0].owner);
    g.fish_[0].active = false;
    g.update(r.client, {}, 0, 4, 5100);
    assert(g.chests_[0].available());
    r.receive(grab);
    deliver();
    g.swimmer_.x = 20;
    g.swimmer_.z = -38;
    g.update(r.client, {}, 0, 0, 5200);
    auto crab = r.wire.last(dive::k_handleCrabCollision);
    assert(crab.u32() == 42);
    status = crab.blob();
    assert(status.len == 8 && !memcmp(status.data, "treasure", 8));
    r.receive(drop);
    r.receive(crabHit);
    deliver();
    g.update(r.client, {}, 0, 4, 9200);
    r.receive(grab);
    deliver();
    g.swimmer_.x = 0;
    g.swimmer_.z = 34;
    g.update(r.client, {}, 0, 0, 9300);
    assert(!r.wire.last(dive::k_treasureRecovered).remaining());
    assert(g.recoveries_ == 1 && g.swimmer_.hasTreasure);
    r.receive(recover);
    deliver();
    assert(g.recoveries_ == 2 && !g.swimmer_.hasTreasure && g.chests_[0].x == 7);
}

static void fishWaves() {
    Round r;
    r.mg.trolleyZone = 9000;
    r.mg.started = false;
    game::DivingGame g;
    g.init(r.client, 10000, false);
    auto spawn = [&](int ts, int lane, int type, int offset) {
        r.receive({dc::DistributedDivingGame::k_fishSpawn, 12,
                   {uint8_t(ts), uint8_t(ts >> 8), uint8_t(type), 0, 0, 0, uint8_t(lane), 0, 0, 0,
                    uint8_t(offset), 0}});
    };
    auto deliver = [&](uint32_t now) {
        Event ev;
        while (r.client.pollEvent(ev)) g.spawnFish(ev, r.client, now);
        g.updateFish(now);
    };
    auto live = [&]() {
        int n = 0;
        for (const auto& f : g.fish_) if (f.active) ++n;
        return n;
    };
    for (int wave = 0; wave < 5; ++wave)
        for (int lane = 0; lane < 6; ++lane)
            spawn(1000 + wave * 160, lane, lane < 4 ? 0 : 3, lane);
    spawn(1789, 0, 0, 9); // 149 centiseconds since the last accepted spawn
    deliver(16400);
    assert(live() == 30 && g.spawnCount_[0] == 5);
    for (int i = 0; i < 30; ++i) assert(g.fish_[i].offset == i % 6);
    assert(std::abs(g.fish_[0].x - 2) < .001f && std::abs(g.fish_[0].z - 23.72f) < .001f);
    assert(g.fish_[24].x == -30);
    r.mg.started = true;
    r.mg.gameStartMs = 17000;
    g.update(r.client, {}, 0, 0, 17000);
    assert(std::abs(g.fish_[0].x - 5) < .001f);
    g.init(r.client, 310000, false);
    // Maximum lifetime in every lane bounds even mixes outside the stock selection tables.
    for (int wave = 0; wave < 18; ++wave) {
        for (int lane = 0; lane < 6; ++lane) spawn(31000 + wave * 150, lane, 2, 4);
        deliver(310000 + wave * 1500);
    }
    assert(live() == 102 && g.spawnCount_[5] == 18);
    deliver(361000);
    assert(live() == 0);
}

static void thief() {
    namespace thief = dc::DistributedCogThiefGame;
    Round r;
    r.client.clockDeltaMs_ = -900000;
    game::CogThiefGame g;
    g.init("", 2000, 2, 0);
    g.pieModel_.ready = true;
    auto& cog = g.sim_.cogs[0];
    auto& barrel = g.sim_.barrels[0];
    g.update(r.client, {}, 0, 1, 1000);
    assert(cog.pos.x == 35 && !r.wire.count);
    r.receive(seekBarrel);
    r.receive(seekToon);
    g.update(r.client, {}, 0, 2, 1000);
    auto hit = r.wire.last(thief::k_hitBySuit);
    assert(hit.u32() == 42 && hit.i32() == 90100 && hit.i8() == 6);
    assert(cog.pos.x < 35 && g.sim_.cogs[6].hitPending);
    r.receive(toonReset);
    g.update(r.client, {}, 0, 4, 2000);
    assert(!g.sim_.cogs[6].hitPending && g.sim_.cogs[6].pos.y == 27);
    auto contact = r.wire.last(thief::k_cogHitBarrel);
    assert(contact.i32() == 90200 && contact.i8() == 0 && contact.i8() == 0);
    assert(cog.carryingBarrel < 0);
    // A confirmed Toon hit blocks a throw until recovery finishes.
    g.update(r.client, {}, KEY_A, .01f, 2100);
    assert(r.wire.count == 2);
    r.receive(carry);
    r.receive(flee);
    g.tx_ = 6.5f;
    g.ty_ = 15;
    g.th_ = 180;
    g.update(r.client, {}, KEY_A, 0, 5000);
    auto pie = r.wire.last(thief::k_throwingPie);
    assert(pie.u32() == 42 && pie.i32() == 90500 && pie.i32() == 18000);
    assert(pie.i32() == 650 && pie.i32() == 1500 && pie.i32() == 0);
    render::Renderer renderer;
    // Stock getTossPieInterval starts the fly track at 16/24 s and pieTrack.start
    // clamps elapsedTime to that, so the pie leaves the hand at the release point
    // on the throw frame and flies from t=0. Step in small increments to catch it.
    g.update(r.client, {}, 0, .05f, 5050);
    g.draw(renderer);
    assert(g.sim_.pie.active && !cog.hitPending && r.wire.count == 3);
    assert(renderer.lastModel == &g.pieModel_ && std::abs(renderer.modelY - 11.03f) < .001f);
    g.update(r.client, {}, 0, .05f, 5100);
    g.draw(renderer);
    assert(g.sim_.pie.active && !cog.hitPending && std::abs(renderer.modelY - 8.03f) < .001f);
    g.update(r.client, {}, 0, .05f, 5150);
    auto splat = r.wire.last(thief::k_pieHitSuit);
    assert(splat.u32() == 42 && splat.i32() == 90515 && splat.i8() == 0);
    assert(splat.i32() == 463 && splat.i32() == 483 && !g.sim_.pie.active);
    assert(cog.hitPending && barrel.carriedByCog == 0);
    r.receive(pieDrop);
    r.receive(pieReset);
    g.update(r.client, {}, 0, 0, 5800);
    assert(!cog.hitPending && cog.pos.x == 35 && barrel.carriedByCog < 0 && std::abs(barrel.pos.y - 4.83f) < .001f);
    r.receive(seekDropped);
    r.receive(carryAgain);
    r.receive(fleeAgain);
    g.update(r.client, {}, 0, 5, 10000);
    assert(cog.pos.x == 14 && cog.pos.y == 28 && !barrel.stolen);
    auto back = r.wire.last(thief::k_cogAtReturnPos);
    assert(back.i32() == 91000 && back.i8() == 0 && back.i8() == 0);
    r.receive(stolen);
    r.receive(theftDrop);
    g.update(r.client, {}, 0, .01f, 10100);
    assert(barrel.stolen && cog.carryingBarrel == -1 && !strcmp(g.line(0), "Barrels: 3/4"));
}

static void ice() {
    namespace ice = dc::DistributedIceGame;
    Round r;
    r.client.avatarId_ = 43;
    game::IceGame g;
    g.init("", 2, 1, 1001, 1000);
    g.onSetMatchAndRound(0, 0);
    assert(g.numTreasures_ == 2 && g.numPenalties_ == 1);
    auto batch = [&](int item) {
        r.receive({ice::k_setTreasureGrabbed, 8, {42, 0, 0, 0, uint8_t(item)}});
        r.receive({ice::k_setPenaltyGrabbed, 8, {42, 0, 0, 0, 0}});
        r.receive({ice::k_setPenaltyGrabbed, 8, {42, 0, 0, 0, 1}});
        r.receive({ice::k_setScores, 8, {0, 0, 4, 0, 3, 0, 9, 0}});
        Event ev;
        while (r.client.pollEvent(ev)) g.onServer(ev, r.mg);
        assert(!g.treasures_[0].grabbed && g.penalties_[0].grabbed && !g.penalties_[1].grabbed);
    };
    batch(1);
    assert(g.treasures_[1].grabbed);
    batch(2);
    assert(!g.treasures_[2].grabbed);
    // Exercise a third treasure in the bounded pool as well.
    g.numTreasures_ = 3;
    batch(2);
    assert(g.treasures_[2].grabbed);
    g.state_ = game::IceGame::State::Sliding;
    g.sim_.tires[1].x = 3;
    g.sim_.tires[1].y = 4;
    assert(strstr(g.line(1), "Dist: 5.0") && g.score() == 9 && !strcmp(g.line(2), "Score: 9"));
}

static void race() {
    for (int choice = 0; choice <= 4; ++choice) {
        Round r;
        game::RaceGame g;
        g.init("");
        const uint8_t chance[] = {3, 2};
        g.onSetChancePositions(chance, 2);
        auto press = [&](u32 keys) { g.update(r.client, {}, keys, .01f, 1000, true); };
        if (!choice) press(KEY_DLEFT);
        for (int i = 1; i < choice; ++i) press(KEY_DRIGHT);
        assert(g.selectedChoice_ == choice && !r.wire.count);
        r.wire.blocked = true;
        press(KEY_A);
        assert(!g.choiceSubmitted_ && g.selectedChoice_ == choice);
        r.wire.blocked = false;
        press(0);
        assert(!r.wire.count);
        press(KEY_A);
        press(KEY_A);
        assert(r.wire.count == 1 && g.choiceSubmitted_);
        assert(r.wire.last(dc::DistributedRaceGame::k_setAvatarChoice).u8() == choice);
        const int8_t moves[] = {int8_t(choice), 0};
        const uint8_t positions[] = {uint8_t(choice), 0};
        g.onSetServerChoices(moves, positions, nullptr, 2, 2);
        g.update(r.client, {}, 0, 10, 11000, false);
        assert(g.shownPos_[0] == choice && !strstr(g.line(2), "bean"));
    }
}

static void mazeClaims() {
    namespace maze = dc::DistributedMazeGame;
    Round r;
    game::MazeGame g;
    g.init(r.client, 1000, false);
    g.numSuits_ = 0;
    g.numTreasures_ = 2;
    const auto& pos = game::maze::maze().treasures[0];
    g.toonX_ = pos[0] - 1; // stay outside the adjacent treasure's 2.14-unit radius
    g.toonY_ = pos[1];
    r.wire.blocked = true;
    g.update(r.client, {}, 0, 0, 1100);
    assert(!r.wire.count && !g.treasuresCollected_);
    g.toonX_ = 0;
    g.toonY_ = 0;
    r.wire.blocked = false;
    g.update(r.client, {}, 0, 0, 1200);
    g.update(r.client, {}, 0, 0, 1250);
    assert(r.wire.count == 1 && !r.wire.last(maze::k_claimTreasure).u32());
    assert(!g.treasuresGone_ && !g.treasuresCollected_);
    r.receive({maze::k_setTreasureGrabbed, 8, {43}});
    r.receive({maze::k_setTreasureGrabbed, 8, {42}});
    r.receive({maze::k_setTreasureGrabbed, 8, {42, 0, 0, 0, 1}});
    r.receive({maze::k_allTreasuresTaken, 0, {}});
    Event ev;
    while (r.client.pollEvent(ev))
        if (ev.type == EventType::MazeTreasureGrabbed) g.onTreasureGrabbed(ev.doId, uint32_t(ev.arg));
    g.update(r.client, {}, 0, 0, 1300);
    assert(g.isDone() && g.treasuresGone_ == 2 && g.treasuresCollected_ == 1);
    assert(strstr(g.line(2), "Yours: 1  Team bonus: +8"));
    assert(game::maze::calculateScore(15, true) == 9.25 && game::maze::calculateScore(0, true) == 9);
}

static void mazePendingDraw() {
    // A treasure with a claim in flight must not render while the AI decides
    // (QA-20261119-1963 finding 10); the retry path itself is untouched.
    namespace maze = dc::DistributedMazeGame;
    Round r;
    game::MazeGame g;
    g.init(r.client, 1000, false);
    g.numSuits_ = 0;
    g.numTreasures_ = 1;
    const auto& pos = game::maze::maze().treasures[0];
    g.toonX_ = pos[0];
    g.toonY_ = pos[1];
    g.update(r.client, {}, 0, 0, 1100);
    assert(r.wire.count == 1 && !r.wire.last(maze::k_claimTreasure).u32());
    assert(g.claims_[0] == game::MazeGame::Claim::Pending);
    render::Renderer renderer;
    g.treasureModel_.ready = true;
    g.draw(renderer);
    assert(renderer.lastModel != &g.treasureModel_);
}

static void roundResults() {
    for (int slot : {0, 1}) {
        Round r;
        r.client.avatarId_ += slot;
        r.mg.trolleyZone = 9000;
        game::VineGame vines;
        vines.init(r.client, 1000, false);
        assert(!*vines.line(2));
        r.receive(vinePartial);
        r.receive(vineFinish);
        Event ev;
        while (r.client.pollEvent(ev)) {
            assert(ev.type == EventType::VineSetScore);
            vines.onScore(ev, r.client.avatarId());
        }
        assert(!strcmp(vines.line(2), slot ? "Score: 17" : "Score: 5"));

        game::PatternGame dance;
        dance.init("");
        r.receive({dc::DistributedPatternGame::k_setPattern, 5, {3, 0, 0, 1, 2}});
        assert(r.client.pollEvent(ev) && ev.type == EventType::PatternSetPattern);
        dance.onSetPattern(r.mg.patternSeq, r.mg.patternSeqLen);
        r.receive(danceResult);
        assert(r.client.pollEvent(ev) && ev.type == EventType::PatternSetPlayerPatterns);
        dance.onResults(ev, slot, r.client.avatarId());
        assert(strstr(dance.line(2), "Correct") && !strstr(dance.line(2), "bean"));
        assert(bool(strstr(dance.line(2), "fastest")) == bool(slot));
    }
}

int main() {
    roundResults();
    mazeClaims();
    mazePendingDraw();
    race();
    ice();
    pairing();
    memoryGlow();
    cannon();
    ring();
    target();
    targetRetries();
    tug();
    dive();
    fishWaves();
    thief();
    puts("Stock minigame replays passed");
}
