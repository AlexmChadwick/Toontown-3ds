#pragma once
namespace tt::world {
struct JntTrack {
    void unload() {}
    bool loaded() const { return false; }
    bool load(const char*) { return false; }
    int joint(const char*) const { return -1; }
    bool sample(int, float, C3D_Mtx*) const { return false; }
};
}
