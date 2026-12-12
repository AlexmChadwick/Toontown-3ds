// Run the actual wrapped stdio/stat code against an in-memory file lookup.
#include "core/data_paths.h"
#include <sys/stat.h>
#include <cassert>
#include <cstdio>
#include <string>

static bool marked;
static int reads;
static std::string last;
static bool lookup(const char* p) {
    ++reads;
    last = p;
    if (last == "romfs:/full-game") return marked;
    return last == "romfs:/data/zones/2000.tz" || last.compare(0, 6, "sdmc:/") == 0;
}
extern "C" FILE* __real_fopen(const char* p, const char*) { return lookup(p) ? stdin : nullptr; }
extern "C" int __real_stat(const char* p, struct stat*) { return lookup(p) ? 0 : -1; }
extern "C" FILE* __wrap_fopen(const char*, const char*);
extern "C" int __wrap_stat(const char*, struct stat*);

int main() {
    const char* zone = "sdmc:/3ds/toontown3ds/data/zones/2000.tz";
    const char* stale = "sdmc:/3ds/toontown3ds/data/audio/old.tsnd";
    const char* settings = "sdmc:/3ds/toontown3ds/server.txt";
    struct stat st{};
    for (bool full : {false, true}) {
        marked = full;
        assert(tt::data::init() == full);
        assert(__wrap_fopen(zone, "rb") && last == "romfs:/data/zones/2000.tz");
        assert(!__wrap_stat(zone, &st) && last == "romfs:/data/zones/2000.tz");
        reads = 0;
        assert((__wrap_fopen(stale, "rb") == nullptr) == full);
        assert((__wrap_stat(stale, &st) == -1) == full);
        auto fd = [](const char* name) { return lookup(name) ? 7 : -1; };
        assert(tt::data::readAsset(stale, -1, fd) == (full ? -1 : 7));
        assert(reads == (full ? 3 : 6));
        assert(tt::data::readAsset(zone, -1, fd) == 7 && last == "romfs:/data/zones/2000.tz");
        for (const char* mode : {"wb", "r+", "rb+", "a"})
            assert(__wrap_fopen(zone, mode) && last == zone);
        assert(__wrap_fopen(settings, "r") && last == settings);
        const std::string longPath = std::string(zone) + std::string(400, 'x');
        assert((__wrap_fopen(longPath.c_str(), "rb") == nullptr) == full);
        if (full) assert(errno == ENAMETOOLONG);
    }
}
