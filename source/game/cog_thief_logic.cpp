#include "game/cog_thief_logic.h"

#include <cmath>

namespace tt::cogthief {

int calcScore(float timeElapsed) {
    if (timeElapsed < 0.0f) timeElapsed = 0.0f;
    if (timeElapsed > kGameDuration) timeElapsed = kGameDuration;
    float range = static_cast<float>(kMaxScore - kMinScore);
    float score = range * (timeElapsed / kGameDuration) + static_cast<float>(kMinScore);
    return static_cast<int>(score + 0.5f);
}

int evaluateFinalScore(float timeElapsed, int barrelsStolen) {
    int score = calcScore(timeElapsed);
    if (barrelsStolen == 0) {
        score += 8; // solo perfect bonus
    }
    return score;
}

void Simulation::init(int cogCount, float speed) {
    numCogs = cogCount < kMaxCogs ? cogCount : kMaxCogs;
    cogSpeed = speed;
    for (int i = 0; i < kNumBarrels; i++) {
        barrels[i].pos = kBarrelStart[i];
        barrels[i].carriedByCog = -1;
        barrels[i].stolen = false;
    }
    for (int i = 0; i < numCogs; i++) {
        cogs[i] = Cog{};
        cogs[i].pos = kCogStart[i];
    }
    pie.active = false;
}

void Simulation::apply(const Command& cmd) {
    if (cmd.kind == Command::Kind::Stolen) {
        if (cmd.barrel >= 0 && cmd.barrel < kNumBarrels) barrels[cmd.barrel].stolen = true;
        return;
    }
    if (cmd.cog < 0 || cmd.cog >= numCogs) return;
    Cog& c = cogs[cmd.cog];
    if (cmd.kind == Command::Kind::Goal) {
        if ((cmd.goal == CogGoal::Barrel && (cmd.id < 0 || cmd.id >= kNumBarrels)) ||
            (cmd.goal == CogGoal::RunAway && (cmd.id < 0 || cmd.id >= kNumReturns)) ||
            (cmd.goal == CogGoal::Toon && (cmd.id <= 0 || cmd.id > UINT32_MAX)) ||
            cmd.goal > CogGoal::RunAway) return;
        c.pos = cmd.pos;
        c.goal = cmd.goal;
        c.target = uint32_t(cmd.id);
        c.reported = false;
        if (cmd.goal == CogGoal::None) c.hitPending = false;
        return;
    }
    if (cmd.barrel < 0 || cmd.barrel >= kNumBarrels) return;
    Barrel& b = barrels[cmd.barrel];
    if (cmd.kind == Command::Kind::Carry) {
        if (b.stolen || b.carriedByCog >= 0 || c.carryingBarrel >= 0) return;
        c.pos = b.pos = cmd.pos;
        c.carryingBarrel = cmd.barrel;
        b.carriedByCog = cmd.cog;
        c.reported = false;
    } else if (cmd.kind == Command::Kind::Drop && b.carriedByCog == cmd.cog) {
        b.pos = cmd.pos;
        b.carriedByCog = c.carryingBarrel = -1;
        c.goal = CogGoal::None;
        // After a theft the AI sends a drop even though the barrel stays hidden.
        if (b.stolen) c.pos = kCogStart[cmd.cog];
    }
}

void Simulation::move(int index, const Vec3& target, float dt) {
    Cog& c = cogs[index];
    const float dx = target.x - c.pos.x, dy = target.y - c.pos.y;
    const float distance = std::sqrt(dx * dx + dy * dy);
    const float travel = cogSpeed * dt;
    if (distance <= travel) c.pos = target;
    else {
        c.pos.x += dx * travel / distance;
        c.pos.y += dy * travel / distance;
    }
    c.pos.z = 0;
    if (c.carryingBarrel >= 0) {
        Barrel& barrel = barrels[c.carryingBarrel];
        barrel.pos = c.pos;
        barrel.pos.z += 1.5f;
    }
}

bool Simulation::pieTouches(int index) const {
    if (!pie.active) return false;
    const Vec3& pos = cogs[index].pos;
    const float dx = pos.x - pie.pos.x, dy = pos.y - pie.pos.y;
    // Pie sphere (0.5) against the Cog's vertical tube (1.25, z 0 to 4).
    const float dz = std::fmax(0.f, pie.pos.z - 4.f);
    return dx * dx + dy * dy + dz * dz <= 1.75f * 1.75f;
}

void Simulation::updatePie(float secondsSinceThrow) {
    if (!pie.active) return;
    // Stock getTossPieInterval starts the fly track at 16/24 s and pieTrack.start
    // clamps elapsedTime to that, so the pie leaves the hand at the release point
    // on the throw frame and flies from t=0. There is no wind-up hold.
    const float t = secondsSinceThrow;
    pie.pos = {pie.origin.x + pie.vel.x * t, pie.origin.y + pie.vel.y * t,
               pie.origin.z + (pie.vel.z - 16.0f * t) * t};
    if (pie.pos.z <= 0) pie.active = false;
}

bool Simulation::throwPie(float toonX, float toonY, float toonHeading) {
    if (pie.active) return false;
    const float rad = toonHeading * 3.14159265f / 180.0f;
    const float s = std::sin(rad), c = std::cos(rad);
    pie = Pie{};
    pie.active = true;
    pie.heading = rad;
    // getTossPieInterval rotates the hand offset into world space. At power
    // zero the one-second, 100-unit trajectory starts at (0,100,16) times 0.6.
    pie.pos = pie.origin = {toonX + .52f * c - .97f * s, toonY + .52f * s + .97f * c, 2.24f};
    pie.vel = {-60 * s, 60 * c, 9.6f};
    return true;
}

int Simulation::barrelsStolenCount() const {
    int count = 0;
    for (int i = 0; i < kNumBarrels; i++) {
        if (barrels[i].stolen) count++;
    }
    return count;
}

bool Simulation::allBarrelsStolen() const {
    return barrelsStolenCount() >= kNumBarrels;
}

} // namespace tt::cogthief
