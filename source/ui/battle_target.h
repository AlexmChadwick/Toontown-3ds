#pragma once

#include "world/battle.h"

namespace tt::ui {

// The server compacts the formation when a Cog leaves. Match actions to
// the Cog on the last drawn card, even if the next roster has arrived.
class BattleTarget {
public:
    void show(const world::BattleView& v) {
        const int i = slot(v);
        selected_ = i >= 0 ? v.cogs[i].doId : 0;
        for (int k = 0; k < net::kBattleSuits; ++k)
            visible_[k] = k < v.numCogs && v.cogs[k].active ? v.cogs[k].doId : 0;
    }

    int slot(const world::BattleView& v) const {
        int first = -1;
        for (int i = 0; i < v.numCogs; ++i) {
            if (!v.cogs[i].active) continue;
            if (v.cogs[i].doId == selected_) return i;
            if (first < 0) first = i;
        }
        return first;
    }

    bool matches(const world::BattleView& v, int i) const {
        return i >= 0 && i < v.numCogs && v.cogs[i].active && visible_[i] == v.cogs[i].doId;
    }

    void select(const world::BattleView& v, int i) {
        if (matches(v, i)) selected_ = v.cogs[i].doId;
    }

    uint32_t selected() const { return selected_; }

private:
    uint32_t selected_ = 0;
    uint32_t visible_[net::kBattleSuits] = {};
};

} // namespace tt::ui
