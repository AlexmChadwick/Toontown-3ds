// Run the actual wrapped stdio/stat code against an in-memory file lookup.
#include "core/data_paths.h"
#include <sys/stat.h>
#include <cassert>
#include <cstdio>
#include <string>

static bool marked;
static bool warm;
static char sample[] = {'a', 0, 'z', '!'};
constexpr char bird[] = "romfs:/baked/audio/amb_tt_bird1.tsnd";
constexpr char wing[] = "romfs:/data/butterfly/wing_1.ttm";
constexpr char joke[] = "romfs:/data/audio/tell_joke.tsnd";
constexpr char knock[] = "romfs:/data/audio/gui_knock.tsnd";
constexpr char text[] = "romfs:/data/zones/2300.kkd";
constexpr char props[] = "romfs:/data/zones/2000.tap";
constexpr char graph[] = "romfs:/data/zones/2300.tsp";
constexpr char exterior[] = "romfs:/data/cogbldg/suit_exterior.bin";
constexpr char sky[] = "romfs:/baked/sky/tt.ttm";
constexpr char cloud1[] = "romfs:/baked/sky/tt_cloud1.ttm";
constexpr char cloud2[] = "romfs:/baked/sky/tt_cloud2.ttm";
constexpr char tutorialMap[] = "romfs:/data/zones/20000.tmap";
constexpr char star[] = "romfs:/data/interiors/props/name_star.ttm";
static bool cached(const char* p) {
    return !strcmp(p, bird) || !strcmp(p, wing) || !strcmp(p, joke) || !strcmp(p, knock) ||
           !strcmp(p, text) || !strcmp(p, props) || !strcmp(p, graph) || !strcmp(p, exterior) ||
           !strcmp(p, sky) || !strcmp(p, cloud1) || !strcmp(p, cloud2) ||
           !strcmp(p, tutorialMap) || !strcmp(p, star);
}
constexpr char clipped[] = "romfs:/baked/title_logo.ttm";
constexpr char tooBig[] = "romfs:/baked/loading_bg.ttm";
static int reads;
static std::string last;
static bool lookup(const char* p) {
    ++reads;
    last = p;
    if (last == "romfs:/full-game") return marked;
    return last == "romfs:/data/zones/2000.tz" || last.compare(0, 6, "sdmc:/") == 0;
}
extern "C" FILE* __real_fopen(const char* p, const char*) {
    if (warm && (cached(p) || !strcmp(p, clipped)))
        return fmemopen(sample, sizeof(sample), "rb");
    return lookup(p) ? stdin : nullptr;
}
extern "C" int __real_stat(const char* p, struct stat* st) {
    if (warm) {
        st->st_size = !strcmp(p, tooBig) ? 2 * 1024 * 1024 : sizeof(sample) + (!strcmp(p, clipped) ? 1 : 0);
        if (cached(p) || !strcmp(p, clipped) || !strcmp(p, tooBig)) return 0;
    }
    return lookup(p) ? 0 : -1;
}
extern "C" FILE* __wrap_fopen(const char*, const char*);
extern "C" int __wrap_stat(const char*, struct stat*);

int main(int argc, char**) {
    const char* zone = "sdmc:/3ds/toontown3ds/data/zones/2000.tz";
    const char* stale = "sdmc:/3ds/toontown3ds/data/audio/old.tsnd";
    const char* settings = "sdmc:/3ds/toontown3ds/server.txt";
    if (argc > 1) {
        assert(!tt::data::init());
        warm = true;
        assert(tt::data::preloadTravel() == 4 * sizeof(sample));
        warm = false;
        for (const char* path : {bird, sky, cloud1, cloud2}) {
            FILE* f = __wrap_fopen(path, "rb");
            assert(f && fgetc(f) == 'a' && !fclose(f));
            assert(!__wrap_fopen(path, "r+"));
        }
        for (const char* path : {wing, tutorialMap, star}) assert(!__wrap_fopen(path, "rb"));
        assert(__wrap_fopen(stale, "rb") == stdin && last == stale);
        assert(__wrap_fopen(settings, "r") == stdin && last == settings);
        return 0;
    }
    struct stat st{};
    for (bool full : {false, true}) {
        marked = full;
        assert(tt::data::init() == full);
        if (!full) assert(!tt::data::preloadTravel());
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
    warm = true;
    assert(tt::data::preloadTravel() == 13 * sizeof(sample));
    warm = false;
    assert(tt::data::preloadTravel() == 13 * sizeof(sample));
    for (const char* path : {joke, knock, text, props, graph, exterior, sky, cloud1, cloud2, tutorialMap, star}) {
        FILE* f = __wrap_fopen(path, path == text || path == props ? "r" : "rb");
        assert(f && fgetc(f) == 'a' && fgetc(f) == 0 && !fclose(f));
        assert(!__wrap_fopen(path, "r+"));
    }
    const char* mapped = "sdmc:/3ds/toontown3ds/data/butterfly/wing_1.ttm";
    FILE* a = __wrap_fopen(mapped, "rb");
    FILE* b = __wrap_fopen(mapped, "rb");
    FILE* c = __wrap_fopen(bird, "rb");
    assert(a && b && c);
    assert(fseek(a, -1, SEEK_END) == 0 && fgetc(a) == '!' && fgetc(a) == EOF);
    assert(fgetc(b) == 'a' && fgetc(b) == 0 && fgetc(b) == 'z');
    assert(fgetc(c) == 'a');
    assert(!__wrap_fopen(bird, "r+") && !__wrap_fopen(clipped, "rb") && !__wrap_fopen(tooBig, "rb"));
    assert(!fclose(a) && !fclose(b) && !fclose(c));
}
