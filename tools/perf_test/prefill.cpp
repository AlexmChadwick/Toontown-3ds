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
    std::puts("Contiguous music prefill and short loop fallback checked");
}
