#pragma once

#include "game/catch_logic.h"
#include "world/asset_batch.h"

namespace tt::game {

// Catch shares its queue with the two purchase sets used after every game.
// Completed descriptors also need clearing before the same paths can load again.
class MinigameAssets {
public:
    void loadCatch(int players) {
        char path[96];
        std::snprintf(path, sizeof(path), "sdmc:/3ds/toontown3ds/data/minigames/catch_ground_%d.ttm",
                      players < 2 ? 2 : players > 4 ? 4 : players);
        batch_.load(ground, path);
        for (int i = 0; i < catchgame::kNumDropTypes; ++i) {
            std::snprintf(path, sizeof(path), "sdmc:/3ds/toontown3ds/data/minigames/catch_%s.ttm",
                          catchgame::dropTypeName(i));
            batch_.load(objects[i], path);
        }
    }

    void loadPurchase() {
        batch_.load(reward, "sdmc:/3ds/toontown3ds/data/minigames/purchase_reward.ttm");
        batch_.load(room, "sdmc:/3ds/toontown3ds/data/minigames/purchase_room.ttm");
    }

    void pump() { batch_.pump(); }
    bool loading() const { return batch_.loading(); }

    // The session fences the GPU before retiring any of these destinations.
    void clear() {
        batch_.clear();
        reward.unload();
        room.unload();
        ground.unload();
        for (auto& object : objects) object.unload();
    }

    render::Model reward, room, ground, objects[catchgame::kNumDropTypes];

private:
    world::BasicAssetBatch<3 + catchgame::kNumDropTypes> batch_;
};

} // namespace tt::game
