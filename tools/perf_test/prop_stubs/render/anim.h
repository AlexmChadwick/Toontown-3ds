#pragma once
#include <string>

namespace tt::render {
struct Anim {
    std::string stem;
    bool load(const char* path);
    void unload() { stem.clear(); }
    void swap(Anim& other) { stem.swap(other.stem); }
    unsigned numVertices() const { return stem == "mismatch" ? 7 : 8; }
    unsigned numFrames() const { return 75; }
    float fps() const { return 12; }
    const float* posOffset() const {
        static const float offset[] = {1, 2, 3};
        return offset;
    }
    const float* posScale() const {
        static const float scale[] = {1.f / 32767, 2.f / 32767, 2.f / 32767};
        return scale;
    }
};
}
