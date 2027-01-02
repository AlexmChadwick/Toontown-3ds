#pragma once
#include <cassert>
#include <cstdio>
#include <string>

namespace tt::render {
struct Model {
    std::string stem;
    bool load(const char* path);
    bool loadFrom(FILE*, unsigned, const char*) { assert(false); return false; }
    void unload() { stem.clear(); }
    void swap(Model& other) { stem.swap(other.stem); }
    unsigned numVertices() const { return 8; }
    unsigned numTriangles() const { return 10; }
};
}
