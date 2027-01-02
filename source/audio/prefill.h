// A new track starts at sample zero. Only combine reads if every slot
// starts before the first loop boundary and fits the existing ring.
#pragma once

#include <cstddef>
#include <cstdint>
#include "audio/tsnd.h"

namespace tt::audio {

constexpr size_t prefillBytes(uint32_t end, uint32_t samples, uint32_t blocks, size_t stride,
                              size_t slots, size_t capacity) {
    if (!slots || !end || !samples || !stride || slots > blocks || slots > capacity / stride) return 0;
    if ((end - 1) / samples < slots - 1) return 0;
    return slots * stride;
}

// Keep at least 1.25 seconds queued before releasing the main thread.
// The existing 20 ms stream poll fills the remaining free slots in order.
// A short loop or unusual format keeps its original complete prefill.
constexpr int startupSlots(int slots, uint32_t samples, uint32_t rate, size_t fullBytes) {
    return fullBytes && slots > 3 && rate && uint64_t(samples) * 12 >= uint64_t(rate) * 5 ? 3 : slots;
}

struct Startup {
    int slots;
    size_t bytes;
};

constexpr Startup musicStartup(const TsndHeader& h, bool loop, int slots, size_t capacity) {
    const size_t full = prefillBytes(loop ? h.loopEnd : h.numSamples, h.blockSamples, h.numBlocks,
                                    h.blockStride, slots, capacity);
    const int initial = startupSlots(slots, h.blockSamples, h.sampleRate, full);
    return {initial, full ? size_t(initial) * h.blockStride : 0};
}

// The standard stereo bake starts with three contiguous blocks. Only a
// complete match can reuse a reader positioned just after this prefix.
constexpr size_t kMusicPrefix = sizeof(TsndHeader) + 2 * sizeof(TsndChannel) + 3 * (kBlockHeaderBytes + 2 * 8192);
constexpr bool matchesPrefix(const TsndHeader& h, Startup start, size_t size) {
    return start.bytes && h.dataOffset >= sizeof(TsndHeader) + h.channels * sizeof(TsndChannel) &&
           h.dataOffset <= size && start.bytes == size - h.dataOffset;
}

} // namespace tt::audio
