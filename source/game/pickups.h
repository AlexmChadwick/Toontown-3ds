#pragma once

#include <cstdint>

namespace tt::game {

// Contact can hide an item before the AI chooses its winner.
template<int Capacity>
class Pickups {
public:
    bool hidden(int item) const { return state_[item] != Available; }
    void claim(int item) { if (!hidden(item)) state_[item] = Pending; }

    bool resolve(uint32_t item, int count, uint32_t winner, uint32_t local) {
        if (!winner || count <= 0 || item >= uint32_t(count) || item >= Capacity || state_[item] == Taken)
            return false;
        state_[item] = Taken;
        ++taken;
        if (winner == local) ++mine;
        return true;
    }

    int taken = 0;
    int mine = 0;

private:
    enum State : uint8_t { Available, Pending, Taken };
    State state_[Capacity] = {};
};

} // namespace tt::game
