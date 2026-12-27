// The arrival movie can run without doors. Admit both leaves or skip the
// pair, including when the second GPU upload fails after a valid preflight.
#pragma once

#include <cstdio>

#include "render/model.h"
#include "world/boss_budget.h"

namespace tt::world {

class BossDoors {
public:
    void prepare(const BossBudget& arena, const char* type) {
        for (int side = 0; side < 2; ++side) {
            std::snprintf(paths_[side], sizeof(paths_[side]),
                          "sdmc:/3ds/toontown3ds/data/cogbldg/hqelev_%s_%s.ttm", type, side ? "right" : "left");
        }
        pending_ = arena.doorsFit(paths_[0], paths_[1]);
    }

    void load() {
        if (!pending_) return;
        pending_ = false;
        if (!leaves[0].load(paths_[0]) || !leaves[1].load(paths_[1])) release();
    }

    void release() {
        pending_ = false;
        for (auto& leaf : leaves) leaf.unload();
    }

    render::Model leaves[2];

private:
    char paths_[2][96] = {};
    bool pending_ = false;
};

} // namespace tt::world
