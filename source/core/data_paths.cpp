// Reads use the same data policy for existence checks, streams and worker
// file descriptors. Configuration, saves and writes keep their SD paths.
#include "core/data_paths.h"

#include <sys/stat.h>
#include <cstdio>

extern "C" {
FILE* __real_fopen(const char* path, const char* mode);
int __real_stat(const char* path, struct stat* st);
}

bool tt::data::init() {
    struct stat st{};
    bundled = __real_stat("romfs:/full-game", &st) == 0;
    return bundled;
}

extern "C" FILE* __wrap_fopen(const char* path, const char* mode) {
    if (!mode || mode[0] != 'r' || std::strchr(mode, '+')) return __real_fopen(path, mode);
    return tt::data::readAsset<FILE*>(path, nullptr, [mode](const char* p) { return __real_fopen(p, mode); });
}

extern "C" int __wrap_stat(const char* path, struct stat* st) {
    return tt::data::readAsset(path, -1, [st](const char* p) { return __real_stat(p, st); });
}
