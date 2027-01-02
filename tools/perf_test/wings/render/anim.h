#pragma once
namespace tt::render {
struct Anim {
    bool load(const char*);
    void unload() { vertices = 0; }
    bool loaded() const { return vertices != 0; }
    unsigned numVertices() const { return vertices; }
    unsigned numFrames() const { return 12; }
    float fps() const { return 12.f; }
    unsigned vertices = 0;
    bool flutter = false;
};
}
