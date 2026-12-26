// Inject one failure at each allocation in the real TTM read and upload paths.
#include <cassert>
#include <citro3d.h>
#include <cstring>
#include "core/log.h"
#include "render/model.h"

static int failAt, attempts, blocks;
static bool locked;
namespace tt::mem {
void linearLock() { assert(!locked); locked = true; }
void linearUnlock() { assert(locked); locked = false; }
}
namespace tt::log { void write(const char*, ...) {} }
namespace tt::render {
static void* malloc(size_t n) { return ++attempts == failAt ? nullptr : std::malloc(n); }
static void* calloc(size_t n, size_t size) { return ++attempts == failAt ? nullptr : std::calloc(n, size); }
}
void* linearAlloc(size_t n) {
    assert(locked);
    void* p = tt::render::malloc(n);
    if (p) ++blocks;
    return p;
}
void linearFree(void* p) {
    assert(locked && p && blocks > 0);
    --blocks;
    std::free(p);
}

using s16 = int16_t;
using GPU_TEXCOLOR = int;
using GPU_TEXTURE_WRAP_PARAM = int;
constexpr int GPU_ETC1 = 12, GPU_REPEAT = 2, GPU_LINEAR = 1, GPU_TEX_2D = 0;
struct C3D_TexInitParams { int width, height, maxLevel, format, type; bool onVram; };
bool C3D_TexInitWithParams(C3D_Tex* t, void*, C3D_TexInitParams p) {
    t->size = p.width * p.height * 4;
    t->maxLevel = p.maxLevel;
    t->data = linearAlloc(C3D_TexCalcTotalSize(t->size, t->maxLevel));
    return t->data != nullptr;
}
void C3D_TexDelete(C3D_Tex* t) { linearFree(t->data); }
void C3D_TexFlush(C3D_Tex*) {}
void C3D_TexSetFilter(C3D_Tex*, int, int) {}
void C3D_TexSetFilterMipmap(C3D_Tex*, int) {}
void C3D_TexSetWrap(C3D_Tex*, int, int) {}
#include "render/model.cpp"

using namespace tt::render;
static FILE* fixture(u32 lastSize = 1280, u32 vertices = 3) {
    FILE* f = tmpfile();
    assert(f);
    Header h{};
    std::memcpy(h.magic, "TTM1", 4);
    h.version = h.numBatches = 1;
    h.numVertices = vertices;
    h.numIndices = 3;
    h.numTextures = 2;
    h.batchTableOffset = sizeof(h);
    h.texTableOffset = h.batchTableOffset + sizeof(Batch);
    h.vertexOffset = h.texTableOffset + 2 * sizeof(TexEntry);
    h.indexOffset = h.vertexOffset + 48;
    Batch batch{};
    batch.numVertices = batch.numIndices = 3;
    TexEntry textures[2]{};
    for (int i = 0; i < 2; ++i) {
        auto& e = textures[i];
        e.width = e.height = 16;
        e.mipLevels = 2;
        e.dataSize = i ? lastSize : 1280;
        e.dataOffset = h.indexOffset + 6 + i * 1280;
    }
    char payload[54 + 2560]{};
    assert(fwrite(&h, sizeof(h), 1, f) && fwrite(&batch, sizeof(batch), 1, f) &&
           fwrite(textures, sizeof(textures), 1, f) && fwrite(payload, sizeof(payload), 1, f));
    return f;
}

static bool exercise(FILE* f, bool staged, int failure) {
    attempts = 0;
    failAt = failure;
    Model model;
    ModelStaging staging;
    bool ok = false;
    if (!staged) ok = model.loadFrom(f, 0);
    else if (staging.read(f, 0, 4096)) {
        int steps = 0;
        while (staging.pending()) {
            assert(++steps <= 16);
            ok = staging.pump(model, 1000) == ModelStaging::Result::Complete;
        }
    }
    assert(!locked && model.loaded() == ok && !staging.pending());
    assert(model.linearBytes() == (ok ? 2614u : 0u));
    assert(blocks == (ok ? 4 : 0));
    model.unload();
    assert(!blocks && !locked);
    return ok;
}

int main() {
    FILE* good = fixture();
    FILE* mismatch = fixture(1279);
    FILE* oversized = fixture(UINT32_MAX);
    FILE* overflow = fixture(1280, 0x10000003);
    for (bool staged : {false, true}) {
        assert(exercise(good, staged, 0));
        const int count = attempts;
        for (int cycle = 0; cycle < 64; ++cycle) {
            for (int i = 1; i <= count; ++i) {
                // Only the coalesced read buffer may fail without losing the model.
                assert(exercise(good, staged, i) == (i == (staged ? 7 : 6)));
                assert(exercise(good, staged, 0));
            }
        }
        assert(!exercise(mismatch, staged, 0));
        assert(!exercise(oversized, staged, 0));
        assert(!exercise(overflow, staged, 0));
    }
    for (FILE* f : {good, mismatch, oversized, overflow}) fclose(f);
    puts("PASS direct and staged model allocation failures, cleanup and mip accounting");
}
