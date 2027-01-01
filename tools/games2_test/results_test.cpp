// Exercise the production minigame decoder and scoring rules without a renderer.
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <cstring>
#define private public
#include "net/client.h"
#undef private
#include "game/photo_logic.h"
#include "game/two_d_logic.h"
#include "game/vine_logic.h"
#include "game/catch_logic.h"
#include "game/maze_logic.h"
#include "game/pickups.h"
#include "game/pattern_logic.h"

using namespace tt;
using namespace tt::net;

static Client client;
static uint8_t buffer[256];
static DatagramWriter packet(buffer, sizeof(buffer));

static void deliver(Minigame& game, uint16_t field) {
    assert(packet.ok());
    DatagramReader reader(packet.data(), packet.size());
    assert(client.applyMinigameField(game, reader, field, false));
    assert(reader.ok() && !reader.remaining());
    packet.reset();
}

static void raceResults() {
    Minigame game{};
    game.numParticipants = 4;
    // All start at 4. Three bean cards, then lane four moves an extra space.
    int8_t choices[20] = {1, 2, 3, 4};
    choices[19] = 1;
    uint8_t positions[20];
    int8_t rewards[20];
    std::memset(rewards, -1, sizeof(rewards));
    for (int i = 0; i < 20; ++i) positions[i] = 5 + i % 4;
    positions[19] = 9;
    rewards[0] = rewards[5] = rewards[10] = 19;
    rewards[15] = 0;
    rewards[19] = 7;
    for (int length = 20; length >= 16; length -= 4) {
        packet.blob(choices, 20);
        packet.blob(positions, 20);
        packet.blob(rewards, length);
        deliver(game, dc::DistributedRaceGame::k_setServerChoices);
        const RaceTurns& turns = game.raceTurns;
        assert(turns.count == 5 && turns.choices[4][3] == 1);
        assert(turns.rewards[3][3] == 0 && turns.rewards[4][3] == (length == 20 ? 7 : -1));
        for (int i = 0; i < 4; ++i) assert(turns.positions[4][i] == (i == 3 ? 9 : 5 + i));
    }
}

static void patternResults() {
    Minigame game{};
    game.numParticipants = 2;
    game.participants[0] = 43;
    game.participants[1] = 42;
    const uint8_t target[] = {0, 3}, wrong[] = {1, 2};
    packet.blob(wrong, 2);
    packet.blob(target, 2);
    packet.u16(0);
    packet.u16(0);
    packet.u32(42);
    deliver(game, dc::DistributedPatternGame::k_setPlayerPatterns);
    patterngame::Simulation sim;
    sim.init();
    sim.setTargetPattern(target, 2);
    auto accept = [&](uint32_t avatar) {
        int slot = game.participantSlot(avatar);
        sim.acceptResult(game.patternAnswers[slot], game.patternLengths[slot],
                         game.numParticipants > 1, game.patternFastestAvId == avatar);
    };
    accept(42);
    accept(42);
    assert(sim.score == 3 && sim.isPerfect);
    sim.setTargetPattern(target, 2);
    accept(43);
    assert(sim.score == 3 && !sim.isPerfect);
    assert(game.participantSlot(99) == -1);
}

static void mazeResults() {
    game::Pickups<game::maze::kMaxTreasures> pickups;
    pickups.claim(0);
    assert(pickups.hidden(0) && !pickups.taken && !pickups.mine);
    assert(pickups.resolve(0, 25, 43, 42));
    assert(!pickups.resolve(0, 25, 42, 42) && !pickups.mine);
    for (int i = 1; i < 25; ++i) assert(pickups.resolve(i, 25, 42, 42));
    assert(pickups.taken == 25 && pickups.mine == 24);
    assert(game::maze::calculateScore(pickups.mine, false) == 2);
    assert(!pickups.resolve(24, 25, 42, 42));
    assert(game::maze::calculateScore(pickups.mine, true) == 10);
}

static void catchResults() {
    game::catchgame::Schedule schedule{};
    schedule.numDrops = 3;
    schedule.drops[0].type = schedule.drops[1].type = game::catchgame::kApple;
    schedule.drops[2].type = game::catchgame::kAnvil;
    game::catchgame::Results results;
    results.drops.claim(0);
    assert(!results.caught(schedule, 0, 43, 42));
    assert(!results.caught(schedule, 0, 42, 42));
    assert(results.drops.hidden(0) && !results.fruit);
    assert(results.caught(schedule, 1, 42, 42));
    assert(!results.caught(schedule, 1, 42, 42));
    assert(results.caught(schedule, 2, 42, 42));
    assert(results.fruit == 1 && results.anvils == 1);
    assert(!results.caught(schedule, 3, 42, 42));
}

static void vineResults() {
    namespace vine = game::vine;
    Minigame mg{};
    for (int hood : {2000, 9000}) {
        mg.trolleyZone = hood;
        vine::Results results;
        results.bananas.claim(0);
        assert(results.bananas.resolve(0, 19, 43, 42));
        assert(!results.bananas.resolve(0, 19, 42, 42) && !results.bananas.mine);
        // Ten seconds left in Toontown Central and Donald's Dreamland.
        int points = vine::calculateScore(0, 10, true, hood == 2000 ? 4 : 9);
        packet.u32(42);
        packet.u32(points);
        deliver(mg, dc::DistributedVineGame::k_setScore);
        results.setScore(mg.vineScoreAv, 42, mg.vineScoreVal);
        results.setScore(43, 42, 99);
        assert(results.scored && results.score == (hood == 2000 ? 8u : 13u));
    }
}

static void iceResults() {
    Minigame mg{};
    mg.numParticipants = 2;
    mg.participants[0] = 43;
    mg.participants[1] = 42;
    packet.i8(1);
    packet.i8(0);
    packet.u16(4);
    packet.i16(7);
    packet.i16(12);
    deliver(mg, dc::DistributedIceGame::k_setScores);
    int points = 0;
    assert(mg.iceScoreAt(mg.participantSlot(42), points) && points == 12);
    assert(!mg.iceScoreAt(mg.participantSlot(99), points));
    mg.iceScoreCount = 1;
    assert(!mg.iceScoreAt(mg.participantSlot(42), points));
}

static void escapeResults() {
    twodgame::Course course{};
    course.numTreasures = 2;
    course.treasures[1].section = 1;
    twodgame::Simulation sim;
    sim.init(&course, 1, 3);
    assert(sim.treasureVisible(0, 0) && sim.treasureVisible(1, 0));
    sim.confirmTreasure(0, 0, 43, 42);
    sim.confirmTreasure(0, 0, 42, 42);
    assert(!sim.treasureVisible(0, 0) && !sim.treasureCount());
    sim.confirmTreasure(1, 0, 42, 42);
    sim.confirmTreasure(1, 0, 42, 42);
    assert(!sim.treasureVisible(1, 0) && sim.treasureCount() == 1);
}

static void photoResults() {
    Minigame mg{};
    mg.numParticipants = 2;
    mg.participants[0] = 43;
    mg.participants[1] = 42;
    photogame::Simulation sim;
    sim.init(mg.numParticipants, 2000, 3);
    for (int i = 0; i < photogame::kOnscreenAssignments; ++i) {
        char label[64], subject[16];
        sim.targetLabel(i, label);
        std::snprintf(subject, sizeof(subject), "Toon %d", sim.assignments[i].subjectIndex + 1);
        assert(std::strstr(label, subject) && sim.assignments[i].poseName[0]);
        assert(std::strstr(label, photogame::poseLabel(sim.assignments[i].poseName)));
    }
    for (const unsigned hood : {1000u, 2000u, 3000u, 4000u, 5000u, 9000u}) {
        const auto* data = photogame::getHoodPhotoData(hood);
        for (int set = 0; set < data->numPoseSets; ++set) {
            for (int i = 0; i < data->poseSets[set].numPoses; ++i) {
                const char* clip = data->poseSets[set].poses[i].name;
                if (!clip) continue;
                const char* name = photogame::poseLabel(clip);
                assert(name[0] >= 'A' && name[0] <= 'Z' && !std::strchr(name, '-'));
                std::strcpy(sim.assignments[0].poseName, clip);
                char label[64];
                sim.targetLabel(0, label);
                assert(std::strstr(label, name) && std::strlen(label) <= 36);
            }
        }
    }
    sim.init(mg.numParticipants, 2000, 3);
    const int local = mg.participantSlot(42);
    assert(sim.submitAIScore(mg.participantSlot(43), 0, 5));
    assert(sim.recordAttempt(local, 0, 4));
    const auto& target = sim.assignments[0];
    assert(target.playerScores[local] == 0 && target.highScorer == 0);
    assert(sim.submitAIScore(local, 0, 4));
    assert(target.playerScores[local] == 4 && target.playerScores[0] == 5);
    assert(!sim.submitAIScore(mg.participantSlot(99), 1, 5));
    assert(sim.scores[local] == 5 && sim.scores[0] == 6);
}

int main() {
    photoResults();
    escapeResults();
    iceResults();
    vineResults();
    catchResults();
    mazeResults();
    patternResults();
    raceResults();
    std::puts("Multiplayer minigame results PASS");
}
