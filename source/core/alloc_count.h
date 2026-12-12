// Heap allocation counter (Linked with -Wl,--wrap=_malloc_r,--wrap=_calloc_r,
// --wrap=_realloc_r,--wrap=_memalign_r). newlib's malloc / new / strdup / fopen all end in
// these, so the counts include C++ new and stdio buffers. One atomic add per call.
// Autotest stats lines print the per-second deltas, split main thread / other threads.
#pragma once

#include <cstdint>

namespace tt::alloc {

struct Counts {
    uint32_t main = 0;  // calls made on the thread that called init()
    uint32_t other = 0; // loader / net / audio threads
};

void init(); // call once on the main thread
Counts counts();

} // namespace tt::alloc
