// The device samples a hand matrix from a JNT track. Track its lifetime
// here and let the controller use its normal fallback rod transform.
#pragma once
#include <citro3d.h>
#include <cassert>

namespace tt::world {
struct JntTrack {
    static inline int live = 0;
    bool loaded = false;

    bool load(const char*) {
        assert(!loaded);
        ++live;
        loaded = true;
        return true;
    }
    void unload() {
        if (loaded) --live;
        loaded = false;
    }
    int joint(const char*) const { return -1; }
    bool sample(int, float, C3D_Mtx*) const { return false; }
};
} // namespace tt::world
