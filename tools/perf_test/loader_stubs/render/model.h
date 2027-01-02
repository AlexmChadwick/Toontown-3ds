#pragma once
#include <cassert>
#include <cstdio>
namespace tt::render {
struct Model {
    inline static bool (*readSnapshot)(FILE*, unsigned, const char*) = nullptr;
    bool loadFrom(FILE* stream, unsigned base, const char* path) {
        assert(readSnapshot);
        return readSnapshot(stream, base, path);
    }
    bool load(const char*) { return true; }
    void unload() {}
    void swap(Model&) {}
};
}
