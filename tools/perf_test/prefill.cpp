#include "audio/prefill.h"

#include <cassert>
#include <cstdio>
#include <cstdint>

int main() {
    using tt::audio::prefillBytes;
    constexpr size_t ring = 128 * 1024;
    constexpr size_t stride = 16416;
    for (size_t slots = 3; slots <= 8; ++slots) {
        for (uint32_t end = 1; end <= 9 * 14336; ++end) {
            const size_t bytes = prefillBytes(end, 14336, 9, stride, slots, ring);
            const bool contiguous = (end + 14335) / 14336 >= slots;
            assert(bytes == (contiguous && slots * stride <= ring ? slots * stride : 0));
        }
    }
    assert(!prefillBytes(1000, 0, 1, 1, 1, ring));
    assert(!prefillBytes(1000, 1, 6, 1, 7, ring));
    assert(!prefillBytes(UINT32_MAX, 1, 8, SIZE_MAX, 8, ring));
    assert(prefillBytes(200000, 14336, 14, stride, 7, ring) == stride * 7);
    using tt::audio::startupSlots;
    assert(startupSlots(7, 14336, 32000, 7 * stride) == 3);
    assert(startupSlots(7, 14336, 32000, 0) == 7);
    assert(startupSlots(7, 14336, 48000, 7 * stride) == 7);
    assert(startupSlots(3, 14336, 32000, 3 * stride) == 3);
    for (int slots = 3; slots <= 8; ++slots) {
        const int initial = startupSlots(slots, 14336, 32000, slots * stride);
        int next = 0;
        for (int s = 0; s < initial; ++s) next = (s + 1) % slots;
        for (int s = initial; s < slots; ++s) {
            assert(next == s);
            next = (next + 1) % slots;
        }
        assert(next == 0);
    }
    std::puts("Contiguous music prefill and short loop fallback checked");
}
