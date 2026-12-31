// Cog Thief minigame pure logic (no 3DS headers). Cog movement, pie trajectory, barrel
// tracking, and scoring formula matching DistributedCogThiefGameAI.
#pragma once

#include <cstdint>

namespace tt::cogthief {

constexpr int kNumBarrels = 4;
constexpr int kMaxCogs = 12; // CogThiefGameGlobals.CogStartingPositions (11 cogs for 4 players)
constexpr float kGameDuration = 60.0f;
constexpr float kToonSpeed = 9.0f;
constexpr float kCogSpeedTTC = 6.0f;
constexpr float kStageHalfWidth = 25.0f;
constexpr float kStageHalfHeight = 18.0f;
constexpr int kMaxScore = 20;
constexpr int kMinScore = 3;

// Barrel positions
struct Vec3 {
    float x = 0;
    float y = 0;
    float z = 0;
};

const Vec3 kBarrelStart[kNumBarrels] = {
    {4.3f, 4.0f, 0.0f},
    {4.3f, -4.0f, 0.0f},
    {-4.3f, 4.0f, 0.0f},
    {-4.3f, -4.0f, 0.0f}
};

const Vec3 kCogStart[kMaxCogs] = {
    {35.0f, 18.0f, 0.0f},
    {35.0f, 0.0f, 0.0f},
    {35.0f, -18.0f, 0.0f},
    {-35.0f, 18.0f, 0.0f},
    {-35.0f, 0.0f, 0.0f},
    {-35.0f, -18.0f, 0.0f},
    {0.0f, 27.0f, 0.0f},
    {0.0f, -27.0f, 0.0f},
    {35.0f, 9.0f, 0.0f},
    {-35.0f, 9.0f, 0.0f},
    {35.0f, -9.0f, 0.0f},
    {-35.0f, -9.0f, 0.0f}
};

constexpr Vec3 kToonStart[] = {{0, 16, 0}, {0, -16, 0}, {-16, 0, 0}, {16, 0, 0}};
constexpr int kNumReturns = 10;
constexpr Vec3 kCogReturn[kNumReturns] = {
    {-35, 28, 0}, {-14, 28, 0}, {14, 28, 0}, {35, 28, 0}, {35, 0, 0},
    {35, -28, 0}, {-14, -28, 0}, {14, -28, 0}, {-35, -28, 0}, {-35, 0, 0}
};

enum class CogGoal : uint8_t { None, Barrel, Toon, RunAway };

// Keep each AI command intact when several suits change goals in one update.
struct Command {
    enum class Kind : uint8_t { Goal, Carry, Drop, Stolen };
    Kind kind;
    int8_t cog;
    int8_t barrel;
    CogGoal goal;
    int64_t id;
    Vec3 pos;
    int32_t timestamp, response;
};

struct Barrel {
    Vec3 pos = {};
    int carriedByCog = -1; // -1 on ground
    bool stolen = false;
};

struct Cog {
    Vec3 pos = {};
    CogGoal goal = CogGoal::None;
    uint32_t target = 0;
    int carryingBarrel = -1;
    bool reported = false;
    bool hitPending = false;
    bool toonContact = false;
    int32_t hitStamp = 0;
};

constexpr float kPieRelease = 16.0f / 24.0f;

struct Pie {
    bool active = false;
    bool released = false;
    float heading = 0;
    Vec3 origin = {};
    Vec3 pos = {};
    Vec3 vel = {};
};

// Calculates base score given time elapsed (0..60).
int calcScore(float timeElapsed);

// Evaluates final score for solo (including perfect bonus if 0 barrels stolen).
int evaluateFinalScore(float timeElapsed, int barrelsStolen);

struct Simulation {
    Barrel barrels[kNumBarrels];
    Cog cogs[kMaxCogs];
    int numCogs = 5;
    float cogSpeed = kCogSpeedTTC;
    Pie pie;

    void init(int cogCount = 5, float speed = kCogSpeedTTC);
    void apply(const Command& cmd);
    void updatePie(float secondsSinceThrow);
    void move(int index, const Vec3& target, float dt);
    bool pieTouches(int index) const;
    bool throwPie(float toonX, float toonY, float toonHeading);
    int barrelsStolenCount() const;
    bool allBarrelsStolen() const;
};

} // namespace tt::cogthief
