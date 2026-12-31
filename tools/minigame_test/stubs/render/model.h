#pragma once
namespace tt::render {
struct Anim {
    bool loaded() const { return false; }
    void unload() {}
    int numFrames() const { return 1; }
    float fps() const { return 24; }
};
struct Model {
    bool ready = false;
    bool loaded() const { return ready; }
    void unload() {}
};
}
