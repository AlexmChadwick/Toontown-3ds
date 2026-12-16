// Reads use the same data policy for existence checks, streams and worker
// file descriptors. Configuration, saves and writes keep their SD paths.
#include "core/data_paths.h"

#include <sys/stat.h>
#include <cstdio>
#include <cstdlib>

extern "C" {
FILE* __real_fopen(const char* path, const char* mode);
int __real_stat(const char* path, struct stat* st);
}

namespace {
// Shared between initial TTC and later arrivals. Never pin GPU allocations.
// Each open gets its own file position. Storage is immutable after startup
// and outlives all worker streams, including on an interrupted shutdown.
constexpr size_t kTravelLimit = 1680 * 1024;
constexpr size_t kEmbeddedLimit = 640 * 1024;
struct Entry {
    char path[64];
    size_t offset, size;
};
Entry travel[47];
unsigned entries = 0;
unsigned char* bytes = nullptr;
size_t used = 0;

void add(const char* path) {
    // A developer build may read mutable SD files or a partial data
    // overlay. Only the art embedded in its own RomFS is immutable.
    if (!tt::data::bundled && std::strncmp(path, "romfs:/baked/", 13)) return;
    const auto limit = tt::data::bundled ? kTravelLimit : kEmbeddedLimit;
    struct stat st{};
    if (entries == sizeof(travel) / sizeof(travel[0]) || std::strlen(path) >= sizeof(Entry::path) ||
        __real_stat(path, &st) || st.st_size <= 0 || static_cast<unsigned long long>(st.st_size) > limit - used)
        return;
    FILE* file = __real_fopen(path, "rb");
    if (!file) return;
    const size_t size = static_cast<size_t>(st.st_size);
    std::setvbuf(file, nullptr, _IONBF, 0);
    const bool ok = std::fread(bytes + used, 1, size, file) == size;
    std::fclose(file);
    if (!ok) return; // a short read must never hide the normal path
    Entry& entry = travel[entries++];
    std::strcpy(entry.path, path);
    entry.offset = used;
    entry.size = size;
    used += size;
}

FILE* openRead(const char* path, const char* mode) {
    if (entries && path && !std::strncmp(path, "romfs:/", 7) &&
        (!std::strcmp(mode, "rb") || !std::strcmp(mode, "r"))) {
        for (unsigned i = 0; i < entries; ++i) {
            const Entry& entry = travel[i];
            if (std::strcmp(path, entry.path)) continue;
            if (FILE* view = fmemopen(bytes + entry.offset, entry.size, "rb")) return view;
            break;
        }
    }
    return __real_fopen(path, mode);
}
} // namespace

size_t tt::data::preloadTravel() {
    if (bytes) return used;
    bytes = static_cast<unsigned char*>(std::malloc(bundled ? kTravelLimit : kEmbeddedLimit));
    if (!bytes) return 0;
    add("romfs:/baked/loading_bg.ttm");
    add("romfs:/baked/title_logo.ttm");
    add("romfs:/baked/loading_gui.ttm");
    char path[64];
    for (int i = 0; i < 6; ++i) {
        static const char* const suffixes[] = {".ttm", "_flutter.tta", "_land.tta"};
        for (const char* suffix : suffixes) {
            std::snprintf(path, sizeof(path), "romfs:/data/butterfly/wing_%d%s", i, suffix);
            add(path);
        }
    }
    for (int i = 1; i <= 3; ++i) {
        std::snprintf(path, sizeof(path), "romfs:/baked/audio/amb_tt_bird%d.tsnd", i);
        add(path);
    }
    static const char* const props[] = {"hq_periscope", "hq_telescope", "petshop_fish"};
    for (const char* prop : props) {
        std::snprintf(path, sizeof(path), "romfs:/data/animprops/%s.ttm", prop);
        add(path);
    }
    // The worker streams all three prop clips on the way home. Use
    // those bytes for the synchronous sky loads after leaving buildings.
    add("romfs:/baked/sky/tt.ttm");
    add("romfs:/baked/sky/tt_cloud1.ttm");
    add("romfs:/baked/sky/tt_cloud2.ttm");
    if (!bundled) {
        // Unbundled builds do not run the destination preview worker.
        static const char* const parts[] = {"right", "left", "hole_right", "hole_left"};
        for (int side = 0; side < 2; ++side) {
            for (const char* part : parts) {
                std::snprintf(path, sizeof(path), "romfs:/baked/hq_doors/hqTT_%d_%s.ttm", side, part);
                add(path);
            }
        }
    }
    add("romfs:/data/zones/2000_trolley.ttm");
    add("romfs:/data/cogdo/shell.ttm");
    add("romfs:/data/cogbldg/suit_exterior.bin");
    add("romfs:/data/audio/gui_knock.tsnd");
    add("romfs:/data/audio/tell_joke.tsnd");
    for (unsigned zone = 2000; zone <= 2300; zone += 100) {
        std::snprintf(path, sizeof(path), "romfs:/data/zones/%u.tap", zone);
        add(path);
        if (zone == 2000) continue;
        std::snprintf(path, sizeof(path), "romfs:/data/zones/%u.kkd", zone);
        add(path);
        // The path planner requires these tiny graphs at street entry.
        std::snprintf(path, sizeof(path), "romfs:/data/zones/%u.tsp", zone);
        add(path);
    }
    // These first appear on the interactive map and the live HQ board,
    // after the tutorial's loading screen has already cleared.
    add("romfs:/data/zones/20000.tmap");
    add("romfs:/data/interiors/props/name_star.ttm");
    if (!used) {
        std::free(bytes);
        bytes = nullptr;
    }
    return used;
}

bool tt::data::init() {
    struct stat st{};
    bundled = __real_stat("romfs:/full-game", &st) == 0;
    return bundled;
}

extern "C" FILE* __wrap_fopen(const char* path, const char* mode) {
    if (!mode || mode[0] != 'r' || std::strchr(mode, '+')) return __real_fopen(path, mode);
    return tt::data::readAsset<FILE*>(path, nullptr, [mode](const char* p) { return openRead(p, mode); });
}

extern "C" int __wrap_stat(const char* path, struct stat* st) {
    return tt::data::readAsset(path, -1, [st](const char* p) { return __real_stat(p, st); });
}
