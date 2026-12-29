// Run through round_host.sh so all translation units use zone_reads.h.
#include "zone_reads.h"
#include "world/zone.h"
#include <cstdlib>
#include <cstring>

namespace tt::log { void write(const char*, ...) {} }

#ifdef __linux__
static unsigned long long rchar() {
    FILE* f = std::fopen("/proc/self/io", "r");
    char line[128];
    unsigned long long v = 0;
    while (f && std::fgets(line, sizeof(line), f))
        if (!std::strncmp(line, "rchar:", 6)) v = std::strtoull(line + 6, nullptr, 10);
    if (f) std::fclose(f);
    return v;
}
#endif

int main(int argc, char** argv) {
    // The three route fixtures fit both speculative metadata and collision limits.
    if (argc < 3) return 2;
    const auto limit = std::strtoull(argv[1], nullptr, 10);
    tt::render::setActiveQuality(false);
    using tt::world::Zone;
    using tt::world::zoneReads;
    int bad = 0;
    for (int i = 2; i < argc; ++i) {
        Zone zone;
        zoneReads = {};
#ifdef __linux__
        const auto start = rchar();
#endif
        bool ok = zone.load(argv[i]);
        const auto cold = zoneReads;
        ok = ok && cold.bytes && (!limit || cold.bytes <= limit);
#ifdef __linux__
        // Keep the buffering regression check wherever procfs is available.
        const auto end = rchar();
        if (start && end) {
            std::printf("Linux rchar %llu bytes\n", end - start);
            ok = ok && end > start && (!limit || end - start <= limit);
        }
#endif
        Zone::Metadata preview;
        zoneReads = {};
        const bool prepared = preview.prepare(argv[i]);
        const auto prep = zoneReads;
        zoneReads = {};
        const bool loaded = zone.load(argv[i], &preview);
        ok = ok && prepared && loaded && prep.bytes == cold.bytes && !zoneReads.calls;
        std::printf("%s %s cold %u/%llu prepared %u/%llu handoff %u/%llu (calls/bytes), %d chunks\n",
                    argv[i], ok ? "ok" : "FAIL", cold.calls, cold.bytes, prep.calls, prep.bytes,
                    zoneReads.calls, zoneReads.bytes, zone.numChunks());
        if (!ok) ++bad;
    }
    return bad ? 1 : 0;
}
