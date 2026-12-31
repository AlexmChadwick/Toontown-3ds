#pragma once
#include "world/asset_batch.h"

#include <3ds.h>
#include <citro3d.h>

#include "game/target_logic.h"
#include "world/battle_fx.h"
#include "world/toon_avatar.h"
#include "net/client.h"
#include "render/model.h"
#include "render/renderer.h"

namespace tt::game {

class TargetGame {
public:
    targetgame::FlightMode flightMode() const { return flight_.mode; }
    void pumpAssets() {
        assetBatch_.pump();
    }
    bool loadingAssets() const {
        return assetBatch_.loading();
    }
    TargetGame() = default;

    void prepare(const char* root, const net::Minigame& mg);
    bool fieldReady() const { return numTargets_ > 0; }
    void shutdown();
    void nextRound();
    void onScore(const net::Event& ev, u32 avatarId) {
        if (ev.doId == avatarId && ev.arg > score_) score_ = ev.arg;
    }

    void update(net::Client& client, const circlePosition& pad, u32 keysDown, float dt, u32 nowMs);
    void draw(render::Renderer& renderer);
    // The umbrella on the local Toon's right hand (its torso frame from the latest draw).
    void drawHeld(render::Renderer& renderer, const world::ToonAvatar& toon);

    void camera(C3D_FVec* eye, C3D_FVec* target) const;
    void toonPose(float* x, float* y, float* z, float* h) const;
    bool isDone() const { return isDone_; }
    int score() const { return score_; }
    int round() const { return round_; }

    const char* title() const { return "Toon Slingshot"; }
    const char* line(int i) const;
    // FogOverlay's white screen opacity near a cloud layer (fogVis * 0.5).
    float fogOverlay() const;

private:
    world::BasicAssetBatch<18> assetBatch_;
    targetgame::FlightState flight_;
    targetgame::TargetRing targets_[targetgame::kMaxTargets];
    int numTargets_ = 0;
    int score_ = 0;
    int round_ = 1;
    bool isDone_ = false;
    bool scoreReported_ = false;

    static constexpr int kRingTypes = 5; // 4 target types, then the jump circle
    render::Model skyModel_, sandModel_, mountModel_[2], cactusModel_[2], trampModel_;
    render::Model ringModel_[kRingTypes];
    render::Model slingModel_, bandModel_, umbrellaOpen_, umbrellaClosed_;
    // The cloud_layer_alpha copies at z 126 (mid) and 100 (skyLow), 'fixed' bin, no depth write.
    render::Model cloudModel_[2];
    // __updateLocalToonTask: each layer's alpha fades out within 20 of the camera's height.
    void cloudAlpha(float* mid, float* low) const;
    void drawClouds(render::Renderer& renderer);
    void drawBand(render::Renderer& renderer);
    // Hand tracks of the clips the umbrella rides on (sit, swim, jump-idle) for the local torso.
    world::JntTrack hands_[3];
    char handKey_[24] = {};
    targetgame::Field field_;
    int targetTypes_[targetgame::kMaxTargets] = {};

    mutable char lines_[3][64] = {};
};

} // namespace tt::game
