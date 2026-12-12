// JNT1 joint tracks: a baked clip's few prop joints (bake_toon.py) for gag props in hand.
#pragma once

#include <cstdint>
#include <cstring>

#ifdef __3DS__
#include <citro3d.h>

namespace tt::world {

// ----------------------------------------------------------------------
// JNT1 Loader & Sampler
// ----------------------------------------------------------------------
struct JntTrack {
    uint16_t jointCount = 0;
    uint32_t frameCount = 0;
    float fps = 12.0f;
    uint32_t dataOffset = 0;
    uint32_t frameStride = 0;
    char names[4][32] = {};
    float* data = nullptr;

    bool load(const char* path);
    void unload();
    bool loaded() const { return data != nullptr; }
    void swap(JntTrack& o) { // plain fields and one owned buffer: no allocation
        const JntTrack t = *this;
        *this = o;
        o = t;
    }
    int findJoint(const char* name) const;
    bool sample(int jointIdx, float t, C3D_Mtx* out) const;
    int joint(const char* name) const {
        for (int i = 0; i < jointCount && i < 4; ++i) if (!strcmp(names[i], name)) return i;
        return -1;
    }
};

} // namespace tt::world

#endif
