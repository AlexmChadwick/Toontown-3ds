#pragma once
namespace tt::render {
struct Anim {
    bool loaded() const { return false; }
    void unload() {}
    int numFrames() const { return 1; }
    float fps() const { return 24; }
};
struct Model {
    bool loaded() const { return false; }
    void unload() {}
};
}
