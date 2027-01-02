#pragma once

#include <cerrno>
#include <cstring>

namespace tt::data {

// Selected once at boot, after romfsInit and before any asset workers start.
// Only full packages have the marker. Partial developer builds keep SD fallback.
inline bool bundled = false;
bool init();

// Optional, once before starting workers. Returns regular heap bytes in use.
size_t preloadTravel();

template<class T, class Read>
T readAsset(const char* path, T failure, Read read) {
    constexpr char sd[] = "sdmc:/3ds/toontown3ds/data/";
    constexpr char rom[] = "romfs:/data/";
    if (!path || std::strncmp(path, sd, sizeof(sd) - 1)) return read(path);
    const char* relative = path + sizeof(sd) - 1;
    const size_t len = std::strlen(relative);
    char mapped[320];
    if (len > sizeof(mapped) - sizeof(rom)) {
        if (!bundled) return read(path);
        errno = ENAMETOOLONG;
        return failure;
    }
    std::memcpy(mapped, rom, sizeof(rom) - 1);
    std::memcpy(mapped + sizeof(rom) - 1, relative, len + 1);
    const T result = read(mapped);
    // An absent optional asset must stay absent even if a previous install
    // left an incompatible file on the card.
    return bundled || result != failure ? result : read(path);
}

} // namespace tt::data
