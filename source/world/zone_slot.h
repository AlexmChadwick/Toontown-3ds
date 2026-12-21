#pragma once

#include <cstdint>

namespace tt::world {

// A repeated generate can arrive before the old treasure finishes
// fading, or while another interest still shows this NPC.
template <class Slots>
auto* zoneSlot(Slots& slots, uint32_t doId) {
    decltype(&slots[0]) vacant = nullptr;
    for (auto& slot : slots) {
        if (slot.active && slot.doId == doId) return &slot;
        if (!slot.active && !vacant) vacant = &slot;
    }
    return vacant;
}

} // namespace tt::world
