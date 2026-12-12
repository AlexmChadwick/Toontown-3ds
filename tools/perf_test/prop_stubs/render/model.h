#pragma once
#include <string>

namespace tt::render {
struct Model {
    std::string stem;
    bool load(const char* path);
    void unload() { stem.clear(); }
    void swap(Model& other) { stem.swap(other.stem); }
    unsigned numVertices() const { return 8; }
    unsigned numTriangles() const { return 10; }
};
}
