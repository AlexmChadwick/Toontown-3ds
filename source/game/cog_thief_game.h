#pragma once

#include "game/minigame_cog.h"
#include "world/asset_batch.h"

#include <3ds.h>
#include <citro3d.h>

#include "game/cog_thief_logic.h"
#include "net/client.h"
#include "render/model.h"
#include "render/renderer.h"

namespace tt::game {

class CogThiefGame {
public:
    void pumpAssets() {
        assetBatch_.pump();
    }
    bool loadingAssets() const {
        return assetBatch_.loading();
    }
    CogThiefGame() = default;

    // hood: the trolley's playground (MinigameGlobals.getSafezoneId), which picks the floor and,
    // with the player count, CogThiefGameGlobals' cog count and speed.
    bool init(const char* root, u32 hood, int numPlayers, int slot);
    void shutdown();

    void update(net::Client& client, const circlePosition& pad, u32 keysDown, float dt, u32 nowMs);
    void draw(render::Renderer& renderer);

    void camera(C3D_FVec* eye, C3D_FVec* target) const;
    void toonPose(float* x, float* y, float* z, float* h) const;
    bool isDone() const { return isDone_; }
    // DistributedCogThiefGame.loadCogs: each Cog's suit type from the game's RandomNumGen(doId).
    void chooseSuitTypes(uint32_t gameDoId);
    int cogs(MinigameCog* out, int max) const;

    const char* title() const { return "Cog Thief"; }
    const char* line(int i) const;

private:
    world::BasicAssetBatch<8> assetBatch_;
    cogthief::Simulation sim_;
    char suitTypes_[cogthief::kMaxCogs][4] = {};
    float cogHeading_[cogthief::kMaxCogs] = {};
    cogthief::Vec3 lastCogPos_[cogthief::kMaxCogs] = {};
    float tx_ = 0.0f;
    float ty_ = 12.0f;
    float th_ = 180.0f;
    float timer_ = 0.0f;
    int slot_ = 0;
    float nextThrow_ = 0;
    float recoverAt_ = 0;
    void advanceCog(net::Client& client, int i, float dt, int32_t stamp);
    void receive(net::Client& client);
    bool isDone_ = false;

    render::Model groundModel_;
    render::Model barrelModel_;
    render::Model tankModel_;
    render::Model pieModel_;
    uint32_t throwMs_ = 0;

    mutable char lines_[3][64] = {};
};

} // namespace tt::game
