// Bytes read by the OS while Zone::load validates each given TZ (Linux /proc rchar).
// Before exact metadata reads, 2200.tz pulled whole 128 KiB stdio blocks per model.
#include "world/zone.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace tt::log { void write(const char*, ...) {} }

static unsigned long long rchar() {
    FILE* f = std::fopen("/proc/self/io", "r");
    char line[128];
    unsigned long long v = 0;
    while (f && std::fgets(line, sizeof(line), f))
        if (!std::strncmp(line, "rchar:", 6)) v = std::strtoull(line + 6, nullptr, 10);
    if (f) std::fclose(f);
    return v;
}

int main(int argc, char** argv) {
    // argv: [max bytes per file] file...
    if (argc < 3) return 2;
    const unsigned long long limit = std::strtoull(argv[1], nullptr, 10);
    tt::render::setActiveQuality(false);
    int bad = 0;
    for (int i = 2; i < argc; ++i) {
        tt::world::Zone zone;
        const unsigned long long a = rchar();
        const bool ok = zone.load(argv[i]);
        const unsigned long long bytes = rchar() - a;
        std::printf("%s %s %llu bytes, %d chunks\n", argv[i], ok ? "ok" : "FAIL", bytes, zone.numChunks());
        if (!ok || (limit && bytes > limit)) ++bad;
    }
    return bad ? 1 : 0;
}
