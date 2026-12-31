#pragma once
#include "world/asset_batch.h"

#include <3ds.h>
#include <citro3d.h>

#include "game/photo_logic.h"
#include "net/client.h"
#include "render/model.h"
#include "render/renderer.h"

namespace tt::game {

class PhotoGame {
public:
    void pumpAssets() {
        assetBatch_.pump();
    }
    bool loadingAssets() const {
        return assetBatch_.loading();
    }
    PhotoGame() = default;

    void init(unsigned hood, const net::Minigame& game, uint32_t avatar);
    void shutdown();

    // autoAim: test autoplay steers the tripod at matching subjects and snaps when on one.
    void update(net::Client& client, const circlePosition& pad, u32 keysDown, u32 keysHeld, float dt, u32 nowMs,
                bool autoAim);
    void draw(render::Renderer& renderer);

    void camera(C3D_FVec* eye, C3D_FVec* target) const;
    void toonPose(float* x, float* y, float* z, float* h) const;
    bool isDone() const { return sim_.isDone; }
    // __setupSubjects: one Toon per PATHS entry walking its path (Simulation::getSubjectPose).
    int numSubjects() const;
    // The subject's pose and its clip name (walk / run / the waypoint emote).
    bool subjectPose(int i, float* x, float* y, float* z, float* h, const char** clip) const;
    void onAIScore(int slot, uint8_t assignment, float stars);

    const char* title() const { return "Photo Fun"; }
    const char* line(int i) const;

private:
    world::BasicAssetBatch<8> assetBatch_;
    photogame::Simulation sim_;
    int slot_ = -1;
    int target_ = 0;
    // The camera is the tripod swivel (upstream __putCameraOnTripod), not a free camera.
    photogame::Swivel swivel_;
    float eyeX_ = 0.0f;
    float eyeY_ = 0.0f;
    float eyeZ_ = 0.0f;
    float shotCooldown_ = 0.0f;
    float timeRemaining_ = 60.0f;
    float elapsed_ = 0.0f;

    render::Model sceneModel_;
    render::Model subjectModel_;

    mutable char lines_[3][64] = {};
};

} // namespace tt::game
