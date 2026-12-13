// c++ -std=c++17 -Itools/anim_test/stubs -Isource tools/perf_test/batch_bounds.cpp
// Exercise the actual staging and publication code without a GPU or game files.
#include <citro3d.h>
#include <cassert>
#include <limits>

using s16 = int16_t;
using GPU_TEXCOLOR = int;
using GPU_TEXTURE_WRAP_PARAM = int;
constexpr int GPU_ETC1 = 12, GPU_REPEAT = 2, GPU_LINEAR = 1, GPU_TEX_2D = 0;
struct C3D_TexInitParams { int width, height, maxLevel, format, type; bool onVram; };
bool C3D_TexInitWithParams(C3D_Tex*, void*, C3D_TexInitParams) { return false; }
void C3D_TexDelete(C3D_Tex*) {}
void C3D_TexFlush(C3D_Tex*) {}
void C3D_TexSetFilter(C3D_Tex*, int, int) {}
void C3D_TexSetFilterMipmap(C3D_Tex*, int) {}
void C3D_TexSetWrap(C3D_Tex*, int, int) {}
void* linearAlloc(size_t n) { return malloc(n); }
void linearFree(void* ptr) { free(ptr); }

#include "render/model.cpp"
void tt::mem::linearLock() {}
void tt::mem::linearUnlock() {}
void tt::log::write(const char*, ...) {}

using namespace tt::render;
using Result = ModelStaging::Result;

struct Fixture {
    Header h{{'T','T','M','1'}, 1, 0, 0, 2, 7, 6, {0.01f, 0.25f, 0.5f}, {3, 1, -1},
             64, 64, 112, 224, 0};
    Batch batches[2] = {};
    s16 vertices[7][8] = {{-20, 1, -1}, {20, 1, 2}, {0, 2, 3}, {32767, 0, 0},
                          {1000, 0, 0}, {2000, 0, 1}, {1000, 1, 2}};
    u16 indices[6] = {0, 1, 2, 2, 0, 1};

    Fixture() {
        batches[0].numVertices = 4; // Last vertex is not referenced.
        batches[1].firstVertex = 4;
        batches[1].numVertices = 3;
        batches[1].firstIndex = 3;
        batches[0].numIndices = batches[1].numIndices = 3;
    }

    void stage(ModelStaging& job, bool enabled = true) const {
        FILE* f = tmpfile();
        assert(f && fwrite(this, sizeof(*this), 1, f) == 1);
        assert(enabled ? job.read(f, 0, sizeof(*this), nullptr, true) : job.read(f, 0, sizeof(*this)));
        fclose(f);
    }
};

int main() {
    ModelStaging job;
    Model model, parked;
    for (bool absolute : {false, true}) {
        Fixture mesh;
        if (absolute) {
            mesh.h.flags = 1;
            for (int j = 3; j < 6; ++j) mesh.indices[j] += 4;
        }
        mesh.stage(job);
        assert(job.pump(model, 1000) == Result::Pending && !model.batchBounds());
        assert(job.pump(model, 1000) == Result::Complete);
        job.reset();
        assert(model.absoluteIndices() && model.indices()[3] == 6);
        const BatchBounds* boxes = model.batchBounds();
        assert(boxes && boxes[0].lo[0] <= 2.8f && boxes[0].hi[0] >= 3.2f && boxes[0].hi[0] < 4);
        assert(boxes[0].lo[2] <= -1.5f && boxes[0].hi[2] >= 0.5f);
        assert(boxes[1].lo[0] <= 13 && boxes[1].hi[0] >= 23 && boxes[1].lo[0] > 12);
        model.swap(parked);
        assert(!model.batchBounds() && parked.batchBounds() == boxes);
        parked.discardBatchIf([](const Model&, const Batch& b) { return b.firstIndex == 0; });
        assert(parked.numBatches() == 1 && parked.batch(0).firstIndex == 3);
        assert(parked.batchBounds()[0].lo[0] > 12);
        parked.unload();
        assert(!parked.batchBounds());
    }
    Fixture mesh;
    mesh.stage(job);
    mesh.stage(job, false); // Reuse a pending worker without publishing its previous table.
    assert(job.pump(model, 1000) == Result::Pending);
    assert(job.pump(model, 1000) == Result::Complete && !model.batchBounds());
    model.unload();
    mesh.h.posScale[0] = std::numeric_limits<float>::infinity();
    mesh.stage(job);
    assert(job.pump(model, 1000) == Result::Pending);
    assert(job.pump(model, 1000) == Result::Complete && !model.batchBounds());
    model.unload();
    for (int kind = 0; kind < 4; ++kind) {
        Fixture bad;
        if (kind == 0) bad.batches[1].firstIndex = UINT32_MAX;
        if (kind == 1) bad.batches[1].numVertices = UINT32_MAX;
        if (kind == 2) bad.indices[3] = 3;
        if (kind == 3) bad.h.flags = 1; // Relative indices cannot address the second batch.
        bad.stage(job);
        assert(job.pump(model, 1000) == Result::Pending);
        assert(job.pump(model, 1000) == Result::Error);
        assert(!model.batchBounds() && !model.loaded() && !job.pending());
    }
}
