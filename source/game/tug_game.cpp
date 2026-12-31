#include "core/gpu_sync.h"
#include "game/tug_game.h"
#include "game/panda_rng.h"
#include "world/toon_avatar.h"

#include <cmath>
#include <cstdio>
#include "core/log.h"

namespace tt::game {

namespace {
constexpr const char* kDir = "sdmc:/3ds/toontown3ds/data/minigames/";

// DistributedTugOfWarGame.load / onstage: the dock room at (0, 18.39, -FloorOffset), scale 0.4.
constexpr float kRoomY = 18.39f;
constexpr float kFloorOffset = 0.025f; // ToontownGlobals.FloorOffset
constexpr float kRoomScale = 0.4f;
// onstage: sky.setZ(-5); TT_sky is baked at scale 2.8 for the cannon game, so undo that.
constexpr float kSkyZ = -5.0f;
constexpr float kSkyBakedScale = 2.8f;
// The toons stand on the dock at z 0.1 (dockPositions); the Cog too (origSuitPosHpr).
constexpr float kDockZ = tuggame::kDockZ;
// The rope runs from the right hand (about 0.5 in front of the toon) to the opponent's hand, at
// hand height. The upstream Rope is a 0.2-thick billboard (rope.ropeNode.setThickness(0.2)).
constexpr float kHandReach = 0.5f;
constexpr float kRopeZ = 2.0f;
constexpr float kRopeThickness = 0.2f;
// initCamera: the game camera at (0, 1.0838, 2.745) with hpr (-1.13, 1.042, 0).
constexpr float kCamX = 0.0f;
constexpr float kCamY = 1.0838f;
constexpr float kCamZ = 2.745f;
constexpr float kCamHeadingDeg = -1.13f;
constexpr float kCamPitchDeg = 1.042f;
constexpr float kCamLookDistance = 20.0f; // the target only sets the view direction
constexpr float kDegToRad = 3.14159265f / 180.0f;
} // namespace

void TugGame::init(net::Client& client, uint32_t nowMs, bool autoPlay) {
    char path[128];
    snprintf(path, sizeof(path), "%sminigame_sky.ttm", kDir);
    assetBatch_.load(sky_, path);
    snprintf(path, sizeof(path), "%stug_dock.ttm", kDir);
    assetBatch_.load(dock_, path);
    snprintf(path, sizeof(path), "%stug_rope.ttm", kDir);
    assetBatch_.load(rope_, path);

    const net::Minigame* mg = client.minigame();
    slot_ = 0;
    numPlayers_ = mg ? mg->numParticipants : 1;
    if (numPlayers_ < 1) numPlayers_ = 1;
    if (numPlayers_ > net::kMinigamePlayers) numPlayers_ = net::kMinigamePlayers;
    if (mg) {
        for (int i = 0; i < numPlayers_; ++i) {
            if (mg->participants[i] == client.avatarId()) slot_ = i;
        }
    }
    arranged_ = false;
    versusCog_ = false;
    for (int i = 0; i < numPlayers_; ++i) baseX_[i] = toonX_[i] = 0;
    if (mg) arrange(*mg);

    state_ = State::WaitGo;
    done_ = false;
    autoPlay_ = autoPlay;
    startMs_ = nowMs;
    lastUpdateMs_ = nowMs;
    suitOffset_ = 0.0f;
    autoTimer_ = 0;
    padDirection_ = -1;

    readySent_ = false; // reportPlayerReady waits for setGameStart (see update)

    snprintf(lines_[0], sizeof(lines_[0]), "Tug-of-War!");
    snprintf(lines_[1], sizeof(lines_[1]), "Alternate buttons as fast as you can!");
    snprintf(lines_[2], sizeof(lines_[2]), "Get Ready...");

    TT_LOG("tug_game: init slot %d/%d, waiting for go signal", slot_, numPlayers_);
}

void TugGame::arrange(const net::Minigame& mg) {
    if (arranged_ || !mg.tugTypeReceived) return;
    arranged_ = true;
    versusCog_ = mg.tugGameType == tuggame::kTugOfWarToonVsCog;
    suitLevel_ = mg.tugSuitType;
    cogBaseX_ = tuggame::dockX(tuggame::suitDockIndex(numPlayers_));
    for (int i = 0; i < numPlayers_; ++i) order_[i] = i;
    if (!versusCog_) {
        RandomNumGen rng(mg.doId);
        rng.shuffle(order_, numPlayers_);
    }
    // calculatePositions shuffles before sorting by hand height within each
    // team. Preserve shuffle order within a side on the handheld.
    constexpr int teams[5][4] = {{}, {2}, {2, 7}, {1, 2, 7}, {1, 2, 7, 8}};
    for (int i = 0; i < numPlayers_; ++i) {
        int dock = versusCog_ ? tuggame::toonDockIndex(numPlayers_, i) : teams[numPlayers_][i];
        baseX_[order_[i]] = toonX_[order_[i]] = tuggame::dockX(dock);
    }
}

void TugGame::finish(net::Minigame::TugResult result) {
    using Result = net::Minigame::TugResult;
    state_ = State::ContestOver;
    done_ = true;
    const char* outcome = result == Result::Win ? "Your team won!" :
                          result == Result::Loss ? "Your team lost." :
                          result == Result::Tie ? "It's a tie!" : "Contest ended.";
    snprintf(lines_[0], sizeof(lines_[0]), "%s", outcome);
    lines_[1][0] = lines_[2][0] = 0;
}

void TugGame::shutdown() {
    assetBatch_.clear();
    ::tt::gpu::frameSync();
    sky_.unload();
    dock_.unload();
    rope_.unload();
}

void TugGame::update(net::Client& client, const circlePosition& pad, u32 kDown, float dt, uint32_t nowMs) {
    const net::Minigame* mg = client.minigame();

    if (!mg || done_) return;
    if (mg->tugStopped) return finish(mg->tugResult);
    arrange(*mg);
    if (!arranged_ || !mg->started) return;
    if (state_ == State::WaitGo) {
        if (!readySent_) readySent_ = client.sendTugPlayerReady(side(slot_));
        if (readySent_ && mg->tugGo) {
            state_ = State::Tugging;
            startMs_ = lastUpdateMs_ = rateTickMs_ = nowMs;
            tracker_.reset(mg->tugFirstButton);
        }
        return;
    }
    if (state_ == State::WaitResult) return;

    const float elapsedSec = static_cast<int>(nowMs - startMs_) / 1000.0f;
    const float idealRate = tuggame::targetRateAt(elapsedSec);
    const int timeLeft = static_cast<int>(tuggame::kGameDuration - elapsedSec);

    if (state_ == State::Tugging) {
        while (nowMs - rateTickMs_ >= 100 && rateTickMs_ - startMs_ < 40000) {
            rateTickMs_ += 100;
            tracker_.tick(tuggame::targetRateAt((rateTickMs_ - startMs_) / 1000.0f));
        }

        const int direction = pad.dx < -70 ? 0 : pad.dx > 70 ? 1 : -1;
        if (kDown & (KEY_DLEFT | KEY_A)) tracker_.press(0);
        else if (kDown & (KEY_DRIGHT | KEY_B)) tracker_.press(1);
        else if (direction >= 0 && direction != padDirection_) tracker_.press(direction);
        padDirection_ = direction;

        if (autoPlay_) {
            autoTimer_ += dt;
            const float interval = 1.0f / idealRate;
            if (autoTimer_ >= interval) {
                autoTimer_ -= interval;
                tracker_.press(tracker_.expected());
            }
        }

        // Send current key rate every 0.2s
        if ((nowMs - lastUpdateMs_) >= 200) {
            lastUpdateMs_ = nowMs;
            // The AI computes right force minus left force. Both are magnitudes.
            const float advantage = numPlayers_ == 3 && side(slot_) == 1 ? 2.0f : 1.0f;
            const float force = tuggame::isAllOut(elapsedSec) ? .75f * tracker_.rate() :
                tuggame::computeForce(tracker_.rate(), idealRate, advantage, tracker_.award());
            client.sendTugKeyRate(tracker_.rate(), force);
        }

        suitOffset_ = mg->tugSuitOffset;
        int losing = -1;
        for (int i = 0; i < numPlayers_; ++i) {
            toonX_[i] = baseX_[i] + mg->tugOffsets[i] / tuggame::kHandycap;
            if (side(i) ? tuggame::checkCogFallen(toonX_[i]) : tuggame::checkToonFallen(toonX_[i]))
                losing = side(i);
        }
        if (versusCog_ && tuggame::checkCogFallen(cogBaseX_ + suitOffset_)) losing = 1;
        if (elapsedSec >= tuggame::kGameDuration || (losing >= 0 && client.sendTugEndOfContest(losing))) {
            state_ = State::WaitResult;
            snprintf(lines_[0], sizeof(lines_[0]), "Waiting for results...");
            lines_[1][0] = lines_[2][0] = 0;
            return;
        }

        snprintf(lines_[0], sizeof(lines_[0]), "Next: %s", tracker_.expected() ? "Right or B" : "Left or A");
        snprintf(lines_[1], sizeof(lines_[1]), "Speed: %d (Target: %.0f)", tracker_.rate(), idealRate);
        snprintf(lines_[2], sizeof(lines_[2]), "Time: %d", timeLeft > 0 ? timeLeft : 0);
    }

}

bool TugGame::playerPose(int i, MinigamePlayer& p) const {
    if (!arranged_ || i < 0 || i >= numPlayers_) return false;
    p.x = toonX_[i];
    p.y = tuggame::kDockY;
    p.z = kDockZ;
    p.h = side(i) ? tuggame::kCogHeading : tuggame::kToonHeading;
    return true;
}

void TugGame::toonPose(float* x, float* y, float* z, float* h) const {
    *x = toonX_[slot_];
    *y = tuggame::kDockY;
    *z = kDockZ;
    *h = side(slot_) ? tuggame::kCogHeading : tuggame::kToonHeading;
}

void TugGame::camera(C3D_FVec* eye, C3D_FVec* target) const {
    // Heading/pitch to a forward vector (Panda: heading 0 looks along +y, pitch up is positive).
    const float h = kCamHeadingDeg * kDegToRad, p = kCamPitchDeg * kDegToRad;
    const float fx = -sinf(h) * cosf(p), fy = cosf(h) * cosf(p), fz = sinf(p);
    *eye = FVec3_New(kCamX, kCamY, kCamZ);
    *target = FVec3_New(kCamX + fx * kCamLookDistance, kCamY + fy * kCamLookDistance, kCamZ + fz * kCamLookDistance);
}

int TugGame::cogs(MinigameCog* out, int max) const {
    if (!versusCog_ || max < 1) return 0;
    // createSuits: the Cog's dock slot, hpr 120, pulled by the server's suit offset.
    MinigameCog& c = out[0];
    c.x = cogBaseX_ + suitOffset_;
    c.y = tuggame::kDockY;
    c.z = kDockZ;
    c.h = tuggame::kCogHeading;
    std::snprintf(c.code, sizeof(c.code), "%s", tuggame::suitCode(suitLevel_));
    c.walking = false; // the tug-o-war pose is not in the Suits animation set; it holds neutral
    return 1;
}

void TugGame::draw(render::Renderer& renderer) {
    C3D_Mtx m;
    Mtx_Identity(&m);

    // The sky dome (TT_sky) at z -5, then the dock room with its water.
    if (sky_.loaded()) {
        Mtx_Identity(&m);
        Mtx_Translate(&m, 0.0f, 0.0f, kSkyZ, true);
        Mtx_Scale(&m, 1.0f / kSkyBakedScale, 1.0f / kSkyBakedScale, 1.0f / kSkyBakedScale);
        renderer.drawModel(sky_, m);
    }
    if (dock_.loaded()) {
        Mtx_Identity(&m);
        Mtx_Translate(&m, 0.0f, kRoomY, -kFloorOffset, true);
        Mtx_Scale(&m, kRoomScale, kRoomScale, kRoomScale);
        renderer.drawModel(dock_, m);
    }

    // Connect adjacent hands in dock order, including the Cog only in its mode.
    if (arranged_ && rope_.loaded()) {
        const int ends = numPlayers_ + int(versusCog_);
        auto hand = [&](int i) {
            if (i == numPlayers_) return cogBaseX_ + suitOffset_ - kHandReach;
            const int slot = order_[i];
            return toonX_[slot] + (side(slot) ? -kHandReach : kHandReach);
        };
        for (int i = 1; i < ends; ++i) {
            const float fromX = hand(i - 1);
            const float toX = hand(i);
            const float midX = (fromX + toX) * 0.5f;
            const float len = std::abs(toX - fromX);
            if (len <= 0.0f) continue;

            Mtx_Identity(&m);
            Mtx_Translate(&m, midX, tuggame::kDockY, kRopeZ, true);
            Mtx_Scale(&m, len, 1.0f, kRopeThickness);
            renderer.drawModel(rope_, m);
        }
    }
}

void TugGame::applyAnimation(world::ToonAvatar& avatar) const {
    if(state_==State::Tugging && tracker_.rate()>0) avatar.playAction(world::kAnimTugOWar,world::ClipMode::Loop);
    else avatar.hold(world::kAnimTugOWar,3/24.0f);
}

} // namespace tt::game
