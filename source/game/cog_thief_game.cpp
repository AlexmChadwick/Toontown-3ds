#include "game/cog_thief_game.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "core/log.h"
#include "game/panda_rng.h"

namespace tt::game {

namespace {
// DistributedCogThiefGame.loadCogs suitTypes.
constexpr const char* kCogThiefSuitTypes[] = {"ds", "ac", "bc", "ms"};
constexpr int kNumCogThiefSuitTypes = 4;
} // namespace

void CogThiefGame::chooseSuitTypes(uint32_t gameDoId) {
    // DistributedMinigame.__createRandomNumGen seeds RandomNumGen(doId); loadCogs is its first use.
    RandomNumGen rng(gameDoId);
    for (int i = 0; i < cogthief::kMaxCogs; ++i) {
        const char* type = kCogThiefSuitTypes[rng.choice(kNumCogThiefSuitTypes)];
        std::snprintf(suitTypes_[i], sizeof(suitTypes_[i]), "%s", type);
        if (i + 1 >= sim_.numCogs) break;
    }
}

int CogThiefGame::cogs(MinigameCog* out, int max) const {
    int n = 0;
    for (int i = 0; i < sim_.numCogs && n < max; ++i) {
        MinigameCog& c = out[n++];
        c.x = sim_.cogs[i].pos.x;
        c.y = sim_.cogs[i].pos.y;
        c.z = sim_.cogs[i].pos.z;
        c.h = cogHeading_[i];
        std::snprintf(c.code, sizeof(c.code), "%s", suitTypes_[i][0] ? suitTypes_[i] : "ds");
        c.walking = sim_.cogs[i].goal != cogthief::CogGoal::None;
    }
    return n;
}


bool CogThiefGame::init(const char* root, u32 hood, int numPlayers, int slot) {
    // DistributedCogThiefGame.load shows one of the board's six stacked floors (floor_TT for
    // any other zone); bake_minigame writes each as cogthief_ground_<hood>.ttm.
    static const struct { u32 zone; const char* code; float speed; } kHoods[6] = {
        {2000, "TT", 6.0f}, {1000, "DD", 6.4f}, {5000, "DG", 6.8f},
        {4000, "MM", 7.2f}, {3000, "BR", 7.6f}, {9000, "DL", 8.0f}};
    int h = 0;
    for (int i = 0; i < 6; ++i)
        if (kHoods[i].zone == hood) h = i;
    // CogThiefGameGlobals.calculateCogs / calculateCogSpeed: 5, 7, 9, 11 cogs for 1-4 players
    // (5 past the table); the speed table is the same for every player count.
    const int numCogs = numPlayers >= 1 && numPlayers <= 4 ? 3 + 2 * numPlayers : 5;
    const float cogSpeed = numPlayers <= 4 && kHoods[h].zone == hood ? kHoods[h].speed : 6.0f;
    char path[256];
    std::snprintf(path, sizeof(path), "%scogthief_ground_%s.ttm", root, kHoods[h].code);
    assetBatch_.load(groundModel_, path);
    std::snprintf(path, sizeof(path), "%scogthief_barrel.ttm", root);
    assetBatch_.load(barrelModel_, path);
    std::snprintf(path, sizeof(path), "%scogthief_tank.ttm", root);
    assetBatch_.load(tankModel_, path);
    assetBatch_.load(pieModel_, "sdmc:/3ds/toontown3ds/data/racing/creampie.ttm");

    sim_.init(numCogs, cogSpeed);
    slot_ = slot >= 0 && slot < net::kMinigamePlayers ? slot : 0;
    tx_ = cogthief::kToonStart[slot_].x;
    ty_ = cogthief::kToonStart[slot_].y;
    th_ = timer_ = nextThrow_ = recoverAt_ = 0;
    for (int i = 0; i < numCogs; ++i) {
        cogHeading_[i] = 0;
        lastCogPos_[i] = sim_.cogs[i].pos;
    }
    isDone_ = false;

    TT_LOG("cog thief: init cogs=%d speed=%.1f", numCogs, cogSpeed);
    return true;
}

void CogThiefGame::shutdown() {
    assetBatch_.clear();
    groundModel_.unload();
    barrelModel_.unload();
    tankModel_.unload();
    pieModel_.unload();
    isDone_ = true;
}

void CogThiefGame::receive(net::Client& client) {
    using namespace cogthief;
    Command cmd;
    while (client.popCogThiefCommand(cmd)) {
        if (cmd.kind == Command::Kind::Goal && cmd.cog >= 0 && cmd.cog < sim_.numCogs) {
            const auto& c = sim_.cogs[cmd.cog];
            // The AI resets the suit with NoGoal and echoes the reporting clock.
            // A peer's clsend broadcast alone cannot take a barrel or hit us.
            if (cmd.goal == CogGoal::None && c.hitPending && c.toonContact && cmd.response == c.hitStamp) {
                tx_ = kToonStart[slot_].x;
                ty_ = kToonStart[slot_].y;
                recoverAt_ = timer_ + 2;
            }
        }
        sim_.apply(cmd);
    }
}

void CogThiefGame::advanceCog(net::Client& client, int i, float dt, int32_t stamp) {
    using namespace cogthief;
    auto& c = sim_.cogs[i];
    if (c.goal == CogGoal::None || c.hitPending) return;
    const bool fleeing = c.goal == CogGoal::RunAway;
    if (fleeing) {
        if (c.carryingBarrel < 0) return;
        sim_.move(i, kCogReturn[c.target], dt);
    } else if (c.goal == CogGoal::Barrel) {
        const auto& b = sim_.barrels[c.target];
        if (!b.stolen && b.carriedByCog < 0) sim_.move(i, b.pos, dt);
    } else if (c.target == client.avatarId()) {
        if (timer_ >= recoverAt_) sim_.move(i, {tx_, ty_, 0}, dt);
    } else if (const auto* peer = client.findToon(c.target)) {
        sim_.move(i, {peer->x, peer->y, 0}, dt);
    }

    const auto& p = c.pos;
    if (p.x == kCogStart[i].x && p.y == kCogStart[i].y) return;
    const float dx = p.x - tx_, dy = p.y - ty_;
    const bool pie = sim_.pieTouches(i);
    if (pie || (timer_ >= recoverAt_ && dx * dx + dy * dy < 4)) {
        const auto av = client.avatarId();
        if (pie ? client.sendCogThiefPieHitSuit(av, stamp, i, p.x, p.y, p.z)
                : client.sendCogThiefHitBySuit(av, stamp, i, p.x, p.y, p.z)) {
            if (pie) sim_.pie.active = false;
            c.hitPending = true;
            c.hitStamp = stamp;
            c.toonContact = !pie;
        }
        return;
    }
    if (c.reported) return;
    if (fleeing) {
        const auto& goal = kCogReturn[c.target];
        if (p.x == goal.x && p.y == goal.y)
            c.reported = client.sendCogThiefAtReturnPos(stamp, i, c.carryingBarrel);
    } else if (c.carryingBarrel < 0) {
        // Barrel sphere (4 at scale .25) against suit sphere (1.25).
        for (int j = 0; j < kNumBarrels; ++j) {
            const auto& b = sim_.barrels[j];
            if (b.stolen || b.carriedByCog >= 0) continue;
            const float x = b.pos.x - p.x, y = b.pos.y - p.y;
            if (x * x + y * y <= 2.25f * 2.25f) {
                c.reported = client.sendCogThiefHitBarrel(stamp, i, j, p.x, p.y, p.z);
                break;
            }
        }
    }
}

void CogThiefGame::update(net::Client& client, const circlePosition& pad, u32 keysDown, float dt, u32 nowMs) {
    const auto* mg = client.minigame();
    if (isDone_ || !mg || !mg->started) return;
    timer_ = int32_t(nowMs - mg->gameStartMs) / 1000.f;
    receive(client);
    if (timer_ >= cogthief::kGameDuration || sim_.allBarrelsStolen()) {
        isDone_ = true;
        TT_LOG("cog thief: game over time=%.1f stolen=%d", timer_, sim_.barrelsStolenCount());
        return;
    }
    const int32_t stamp = int32_t(std::lround(client.networkSeconds(nowMs) * 100));
    if (timer_ < recoverAt_) keysDown = 0;
    float ax = pad.dx / 156.0f;
    float ay = pad.dy / 156.0f;
    float mag = std::sqrt(ax * ax + ay * ay);
    if (mag > 0.15f && timer_ >= recoverAt_) {
        float sp = cogthief::kToonSpeed * (mag > 1.0f ? 1.0f : mag);
        tx_ += (ax / mag) * sp * dt;
        ty_ += (ay / mag) * sp * dt;
        th_ = std::atan2(-ax, ay) * 180.0f / 3.14159265f;
    }

    if (tx_ < -cogthief::kStageHalfWidth) tx_ = -cogthief::kStageHalfWidth;
    if (tx_ > cogthief::kStageHalfWidth) tx_ = cogthief::kStageHalfWidth;
    if (ty_ < -cogthief::kStageHalfHeight) ty_ = -cogthief::kStageHalfHeight;
    if (ty_ > cogthief::kStageHalfHeight) ty_ = cogthief::kStageHalfHeight;

    if ((keysDown & KEY_A) && pieModel_.loaded() && timer_ >= nextThrow_ && !sim_.pie.active &&
        client.sendCogThiefPie(stamp, tx_, ty_, 0, th_)) {
        throwMs_ = nowMs;
        sim_.throwPie(tx_, ty_, th_);
        nextThrow_ = timer_ + 1;
    }

    sim_.updatePie((nowMs - throwMs_) / 1000.0f);
    // CogThief turns to face where it walks (Panda heading: 0 faces +Y).
    for (int i = 0; i < sim_.numCogs; ++i) {
        advanceCog(client, i, dt, stamp);
        const float dx = sim_.cogs[i].pos.x - lastCogPos_[i].x;
        const float dy = sim_.cogs[i].pos.y - lastCogPos_[i].y;
        if (dx * dx + dy * dy > 1e-6f) cogHeading_[i] = std::atan2(-dx, dy) * 57.2957795f;
        lastCogPos_[i] = sim_.cogs[i].pos;
    }
}

void CogThiefGame::draw(render::Renderer& renderer) {
    C3D_Mtx model;
    Mtx_Identity(&model);
    if (groundModel_.loaded()) renderer.drawModel(groundModel_, model);

    if (tankModel_.loaded()) {
        Mtx_Identity(&model);
        Mtx_Translate(&model, 0.0f, 0.0f, 0.0f, false);
        renderer.drawModel(tankModel_, model);
    }

    const auto& pie = sim_.pie;
    if (pie.active && pieModel_.loaded()) {
        Mtx_Identity(&model);
        Mtx_Translate(&model, pie.pos.x, pie.pos.y, pie.pos.z, true);
        Mtx_RotateZ(&model, pie.heading, true);
        Mtx_RotateX(&model, -0.78539816f, true);
        Mtx_Scale(&model, .9f, .9f, .9f);
        renderer.drawModel(pieModel_, model);
    }

    if (barrelModel_.loaded()) {
        for (int i = 0; i < cogthief::kNumBarrels; i++) {
            if (sim_.barrels[i].stolen) continue;
            Mtx_Identity(&model);
            Mtx_Translate(&model, sim_.barrels[i].pos.x, sim_.barrels[i].pos.y, sim_.barrels[i].pos.z, false);
            renderer.drawModel(barrelModel_, model);
        }
    }
}

void CogThiefGame::camera(C3D_FVec* eye, C3D_FVec* target) const {
    if (!eye || !target) return;
    eye->x = 0.0f;
    eye->y = -42.0f;
    eye->z = 32.0f;
    target->x = 0.0f;
    target->y = 0.0f;
    target->z = 0.0f;
}

void CogThiefGame::toonPose(float* x, float* y, float* z, float* h) const {
    if (x) *x = tx_;
    if (y) *y = ty_;
    if (z) *z = 0.0f;
    if (h) *h = th_;
}

const char* CogThiefGame::line(int i) const {
    if (i < 0 || i >= 3) return "";
    switch (i) {
    case 0: {
        int saved = cogthief::kNumBarrels - sim_.barrelsStolenCount();
        std::snprintf(lines_[0], sizeof(lines_[0]), "Barrels: %d/%d", saved, cogthief::kNumBarrels);
        break;
    }
    case 1:
        if (!pieModel_.loaded()) return "Pie model unavailable";
        std::snprintf(lines_[1], sizeof(lines_[1]), "Press A to Throw Pie!");
        break;
    case 2: {
        int left = static_cast<int>(cogthief::kGameDuration - timer_);
        std::snprintf(lines_[2], sizeof(lines_[2]), "Time: %d s", left > 0 ? left : 0);
        break;
    }
    }
    return lines_[i];
}

} // namespace tt::game
