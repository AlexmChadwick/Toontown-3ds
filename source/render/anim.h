// Runtime side of the TTA vertex-animation format (writer: tools/pipeline/tta.py).
#pragma once

#include <3ds.h>
#include <citro3d.h>
#include <cstddef>
#include <cstdio>

namespace tt::render {

// Validated view of an immutable TTA file. The cache owns the bytes and
// must clear the view before reusing or releasing its storage.
class AnimSource {
public:
    bool bind(const void* data, size_t bytes, u32 vertices);
    void clear() { data_ = nullptr; }
    bool ready() const { return data_ != nullptr; }
private:
    friend class Anim;
    const u8* data_ = nullptr;
};

struct AnimHeader {
    char magic[4];
    u16 version;
    u16 flags;
    u32 numVertices;
    u16 numFrames;
    u16 reserved0;
    float fps;
    float posScale[3];
    float posOffset[3];
    u32 framesOffset;
    u32 frameStride;
    u32 attachOffset;
    u32 reserved[2];
};
static_assert(sizeof(AnimHeader) == 64, "must match tta.py header");

class Anim {
public:
    Anim() = default;
    ~Anim();
    Anim(const Anim&) = delete;
    Anim& operator=(const Anim&) = delete;

    // Frames go to linear memory (the GPU reads them directly); attach matrices to the heap.
    bool load(const char* path);
    void unload();
    // Preallocated two-frame window. IO only writes the inactive window on the loader.
    bool reserveWindow(u32 maxVertices);
    bool readWindow(FILE* file, float time, bool loop, u32 vertices, float period=0);
    // Resolve one actor's requested time once for equal part timings.
    // A query never owns or identifies a particular animation window.
    class WindowQuery {
    public:
        WindowQuery(float time, bool loop) : time_(time), loop_(loop) {}
    private:
        friend class Anim;
        void resolve(float fps, u32 frames, float period);
        const float time_;
        const bool loop_;
        u32 frames_ = 0;
        float fps_, period_;
        u32 a, b;
        float blend;
    };
    bool readMemory(const AnimSource& source, WindowQuery& query, float period=0);
    bool windowMatches(WindowQuery& query, float* blend) const;
    // During a late fetch, stop at the common edge of adjacent key pairs.
    // Only use for the same clip. Keep windowMatches for request scheduling.
    bool windowBlend(WindowQuery& query, float* blend) const;
    bool readMemory(const AnimSource& source, float time, bool loop, float period=0) {
        WindowQuery query(time,loop);
        return readMemory(source,query,period);
    }
    bool windowMatches(float time, bool loop, float* blend) const {
        WindowQuery query(time,loop);
        return windowMatches(query,blend);
    }
    bool windowBlend(float time, bool loop, float* blend) const {
        WindowQuery query(time,loop);
        return windowBlend(query,blend);
    }
    void clearWindow() { numFrames_ = 0; attachEnabled_ = false; }
    u32 windowBytes() const { return capacity_ * 16; }
    bool loaded() const { return frames_ != nullptr && numFrames_ != 0; }
    // Exchanges contents (no GPU work): a loader thread fills a staging Anim, the main thread swaps it in.
    void swap(Anim& other);

    u32 numVertices() const { return numVertices_; }
    u32 numFrames() const { return numFrames_; }
    float fps() const { return fps_; }
    float duration() const { return numFrames_ / fps_; }
    const float* posScale() const { return posScale_; }
    const float* posOffset() const { return posOffset_; }
    const void* frame(u32 i) const { return static_cast<const u8*>(frames_) + i * frameStride_; }

    bool hasAttach() const { return attachEnabled_; }
    // Child part's root in this part's space, lerped between frames a and b.
    void attach(u32 a, u32 b, float t, C3D_Mtx* out) const;

    u32 linearBytes() const { return numFrames_ * frameStride_; }

private:
    template<bool Validated, class Read>
    bool fillWindow(const AnimHeader& h, WindowQuery& query, float period, Read read);

    u32 numVertices_ = 0;
    u32 numFrames_ = 0;
    u32 frameStride_ = 0;
    float fps_ = 12.0f;
    float posScale_[3] = {};
    float posOffset_[3] = {};
    void* frames_ = nullptr;
    u32 capacity_ = 0, sourceFrames_ = 0, sourceA_ = 0, sourceB_ = 0;
    float sourcePeriod_ = 0;
    bool attachEnabled_ = false;
    float* attach_ = nullptr; // numFrames x 12 (3x4 row-major)
};

// Samples a looping clip: frame indices a/b and blend weight for time `t` seconds.
void sampleClip(const Anim& anim, float t, u32* a, u32* b, float* blend);

} // namespace tt::render
