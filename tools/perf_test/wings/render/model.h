#pragma once
namespace tt::render {
struct Model {
    bool load(const char*);
    void unload() {}
    unsigned numVertices() const { return 12; }
};
}
