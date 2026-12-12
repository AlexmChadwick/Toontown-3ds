// A new track starts at sample zero. Only combine reads if every slot
// starts before the first loop boundary and fits the existing ring.
#pragma once

#include <cstddef>
#include <cstdint>

namespace tt::audio {

constexpr size_t prefillBytes(uint32_t end, uint32_t samples, uint32_t blocks, size_t stride,
                              size_t slots, size_t capacity) {
    if (!slots || !end || !samples || !stride || slots > blocks || slots > capacity / stride) return 0;
    if ((end - 1) / samples < slots - 1) return 0;
    return slots * stride;
}

} // namespace tt::audio
