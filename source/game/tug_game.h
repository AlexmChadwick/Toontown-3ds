#pragma once
#include "world/asset_batch.h"

#include <3ds.h>
#include <citro3d.h>

#include "game/minigame_cog.h"
#include "game/tug_logic.h"
#include "net/client.h"
#include "render/model.h"
#include "render/renderer.h"

namespace tt::world { class ToonAvatar; }

namespace tt::game {

class TugGame {
public:
    int numPlayers() const { return numPlayers_; }
    void pumpAssets() {
        assetBatch_.pump();
    }
    bool loadingAssets() const {
        return assetBatch_.loading();
    }
    void init(net::Client& client, uint32_t nowMs, bool autoPlay);
    void shutdown();
    void arrange(const net::Minigame& mg);
    void finish(net::Minigame::TugResult result);
    bool playerPose(int i, MinigamePlayer& p) const;
    void update(net::Client& client, const circlePosition& pad, u32 kDown, float dt, uint32_t nowMs);
    void draw(render::Renderer& renderer);

    void toonPose(float* x, float* y, float* z, float* h) const;
    void applyAnimation(world::ToonAvatar& avatar) const;
    bool toonRunning() const { return state_ == State::Tugging; }
    void camera(C3D_FVec* eye, C3D_FVec* target) const;
    // The opponent Cog (toon vs Cog): DistributedTugOfWarGame.createSuits, drawn through world::Suits.
    int cogs(MinigameCog* out, int max) const;

    const char* line(int i) const { return (i >= 0 && i < 3) ? lines_[i] : ""; }
    bool isDone() const { return done_; }

private:
    world::BasicAssetBatch<8> assetBatch_;
    enum class State : uint8_t { WaitGo, Tugging, WaitResult, ContestOver };

    State state_ = State::WaitGo;
    bool done_ = false;
    bool autoPlay_ = false;
    bool readySent_ = false;
    uint32_t startMs_ = 0;
    uint32_t lastUpdateMs_ = 0;
    uint32_t rateTickMs_ = 0;
    float autoTimer_ = 0;
    int padDirection_ = -1;

    int slot_ = 0;
    int numPlayers_ = 1;
    tuggame::KeyTracker tracker_;

    bool arranged_ = false;
    bool versusCog_ = false;
    int order_[net::kMinigamePlayers] = {};
    float baseX_[net::kMinigamePlayers] = {};
    int side(int slot) const { return baseX_[slot] > 0 ? 1 : 0; }
    float suitOffset_ = 0.0f;
    float cogBaseX_ = tuggame::kRightDockX;  // the Cog's dock slot
    float toonX_[net::kMinigamePlayers] = {}; // every toon's dock x plus its server offset (ropes)
    int suitLevel_ = 1;                       // sendGameType suit: the Cog head code

    render::Model sky_;
    render::Model dock_;
    render::Model rope_;

    char lines_[3][64] = {};
};

} // namespace tt::game
