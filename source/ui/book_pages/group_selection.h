// Stable selection for the single visible Groups card. The board can
// change between drawing a frame and handling a button or touch.
#pragma once

#include "net/groups_logic.h"

namespace tt::ui {

struct GroupSelection {
    uint32_t id = 0;
    uint32_t ownId = 0;
    uint8_t command = 0;
    bool changed = false;
    bool confirming = false;

    const groups::GroupView* sync(const groups::GroupsState& board) {
        const auto* own = board.own();
        const uint32_t mine = own ? own->id : 0;
        int at = board.indexOf(id);
        if (mine && mine != ownId) at = board.indexOf(mine);
        if (at < 0 && board.count) {
            int order[groups::kMaxGroups];
            board.rows(order);
            at = order[0];
        }
        ownId = mine;
        const auto* row = at < 0 ? nullptr : &board.groups[at];
        const uint32_t next = row ? row->id : 0;
        uint8_t action = 0;
        if (row && board.managerId && board.selfId) {
            if (mine == next) action = groups::kCmdLeave;
            else if (!mine && !row->full()) action = groups::kCmdJoin;
        }
        if (id && (id != next || command != action)) {
            changed = true;
            confirming = false;
        }
        id = next;
        command = action;
        return row;
    }

    bool move(const groups::GroupsState& board, int step) {
        sync(board);
        int order[groups::kMaxGroups];
        const int count = board.rows(order);
        for (int i = 0; i < count; ++i) {
            if (board.groups[order[i]].id != id) continue;
            if (i + step < 0 || i + step >= count) return false;
            id = board.groups[order[i + step]].id;
            sync(board);
            changed = confirming = false;
            return true;
        }
        return false;
    }

    uint8_t activate(const groups::GroupsState& board) {
        const bool hadCard = id != 0;
        sync(board);
        if (!command) return 0;
        if (changed || !hadCard) {
            changed = false;
            confirming = true;
            return 0;
        }
        confirming = false;
        return command;
    }
};

} // namespace tt::ui
