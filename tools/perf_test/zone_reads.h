#pragma once
#include <cstdio>

// Force-include only for the zone_open target. Count successful logical
// reads in both zone.cpp and collision.cpp, including metadata preparation.
// OS read-ahead and unrelated process I/O are separate from this counter.
namespace tt::world {
struct ZoneReads {
    unsigned long long bytes = 0;
    unsigned calls = 0;
};
inline ZoneReads zoneReads;

// A callable object avoids argument-dependent lookup of the global C function.
inline constexpr auto fread = [](void* dst, size_t size, size_t count, FILE* stream) {
    const size_t done = std::fread(dst, size, count, stream);
    zoneReads.bytes += done * size;
    ++zoneReads.calls;
    return done;
};
} // namespace tt::world
