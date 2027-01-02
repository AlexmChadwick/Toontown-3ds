// Track the last GPU submission with the allocation, including across swaps.
#pragma once
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <utility>

struct C3D_Mtx { struct Row { float x, y, z, w; } r[4]; };
inline void Mtx_Identity(C3D_Mtx*) {}

namespace tt::render {
inline unsigned epoch = 1, allocated = 0;
class Model {
public:
    unsigned bytes = 0, submitted = 0;
    unsigned revision = 0;
    unsigned hiddenRevision() const { return revision; }
    void setHidden(unsigned rev, void*, void*) { assert(submitted < epoch); revision = rev; }
    ~Model() { unload(); }
    bool loaded() const { return bytes != 0; }
    unsigned linearBytes() const { return bytes; }
    void allocate(unsigned n) {
        assert(!loaded() && n);
        allocated += n;
        bytes = n;
    }
    void unload() {
        assert(submitted < epoch && bytes <= allocated);
        allocated -= bytes;
        submitted = bytes = revision = 0;
    }
    void swap(Model& other) {
        std::swap(bytes, other.bytes);
        std::swap(submitted, other.submitted);
        std::swap(revision, other.revision);
    }
    const void* batchBounds() const { return nullptr; }
    void setSignLodBias(float) {}
    template<class Match> void discardBatchIf(Match) {}
    void applyAnisoLodBias() {}
};

class Renderer {
public:
    void setBlendPass(int) {}
    void drawModel(Model& m, const C3D_Mtx&, const void*, const void*, const void*) {
        assert(m.loaded());
        m.submitted = epoch;
    }
};

// The fixture supplies jobs directly and simulates the cost of each upload.
struct ModelStaging {
    enum class Result { Pending, Complete, Error };
    unsigned bytes = 0, costUs = 0, calls = 0, lastBudget = 0;
    Result result = Result::Complete;
    bool read(FILE*, uint32_t, uint32_t, FILE* = nullptr, bool = false) { assert(false); return false; }
    void restoreLegacyGround(uint32_t) { assert(false); }
    Result pump(Model&, unsigned);
    void reset() {}
};
} // namespace tt::render
