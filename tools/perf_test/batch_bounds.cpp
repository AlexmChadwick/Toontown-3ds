// c++ -std=c++17 -Itools/anim_test/stubs -Isource tools/perf_test/batch_bounds.cpp
// Exercise the actual staging and publication code without a GPU or game files.
#include <cassert>
#include <limits>
#include "model_host.h"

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

static void checkLegacyHide(Model& model, bool finite) {
    struct Probe { int batches = 0, triangles = 0; bool finite; };
    Probe probe{0, 0, finite};
    auto prepare = [](void* p, const BatchBounds* bounds) {
        auto& probe = *static_cast<Probe*>(p);
        ++probe.batches;
        assert(bool(bounds) == probe.finite);
        return !bounds || bounds->lo[0] > 12;
    };
    auto hide = [](void* p, const float*, const float*, const float*) {
        ++static_cast<Probe*>(p)->triangles;
        return true;
    };
    model.setHidden(1, hide, &probe, prepare);
    model.setHidden(1, hide, &probe, prepare); // second eye and subsequent frames
    assert(probe.batches == 2 && probe.triangles == (finite ? 1 : 2));
    assert(model.indices()[4] == 6 && model.indices()[5] == 6);
    model.setHidden(0, nullptr, nullptr);
    assert(model.indices()[1] == 1 && model.indices()[2] == 2);
    assert(model.indices()[4] == 4 && model.indices()[5] == 5);
}

static void checkTextureRecovery() {
    ModelStaging job;
    Model model;
    constexpr u32 chain = 512 + 128 + 32; // ETC1, 32x32 down to 8x8
    struct {
        Fixture mesh;
        TexEntry texture{32, 32, GPU_ETC1, 3, 0, 0, sizeof(Fixture) + sizeof(TexEntry), chain, {}};
        u8 pixels[chain]{};
    } file;
    file.mesh.h.numTextures = 1;
    file.mesh.h.texTableOffset = sizeof(Fixture);
    for (u32 declared : {chain - 1, chain}) {
        file.texture.dataSize = declared;
        FILE* f = tmpfile();
        assert(f && fwrite(&file, sizeof(file), 1, f) == 1);
        assert(job.read(f, 0, sizeof(file)));
        assert(job.pump(model, 1000) == Result::Pending);
        if (declared != chain) {
            assert(job.pump(model, 1000) == Result::Error);
            assert(!job.pending() && !model.loaded() && !liveTextures && !linearLocked);
        } else {
            // Reuse both objects on the next frame after the failed upload.
            assert(job.pump(model, 1000) == Result::Pending);
            assert(job.pump(model, 1000) == Result::Complete);
            assert(model.loaded() && liveTextures == 1 && !linearLocked);
            constexpr u32 expected = sizeof(file.mesh.vertices) + sizeof(file.mesh.indices) + chain;
            Model retired;
            model.swap(retired);
            assert(!model.linearBytes() && retired.linearBytes() == expected);
            retired.unload();
            assert(!retired.linearBytes() && !liveTextures && !linearLocked);

            assert(model.loadFrom(f, 0) && model.linearBytes() == expected);
            model.unload();
            assert(!model.linearBytes() && !liveTextures && !linearLocked);
        }
        fclose(f);
    }
}

int main() {
    checkTextureRecovery();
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
    checkLegacyHide(model, true);
    model.unload();
    mesh.h.posScale[0] = std::numeric_limits<float>::infinity();
    mesh.stage(job);
    assert(job.pump(model, 1000) == Result::Pending);
    assert(job.pump(model, 1000) == Result::Complete && !model.batchBounds());
    checkLegacyHide(model, false);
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
