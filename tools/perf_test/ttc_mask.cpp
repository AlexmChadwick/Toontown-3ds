// Feed the actual batch filter the same tables the loader sees, without a GPU.
#include <cassert>
#include <cstdio>
#include <vector>
#include <citro3d.h>
#define private public
#include "render/model.h"
#undef private
#include "world/legacy_hq.h"

using namespace tt::render;
Model::~Model() = default; // The test vectors own the storage.

int main() {
    Model m;
    // ttc_doors.py supplies scale, offset, batch and vertex data for each mesh.
    while (fread(&m.numBatches_, sizeof(u16), 1, stdin)) {
        assert(fread(&m.numVertices_, sizeof(u32), 1, stdin) == 1);
        assert(fread(m.posScale_, sizeof(float), 3, stdin) == 3);
        assert(fread(m.posOffset_, sizeof(float), 3, stdin) == 3);
        std::vector<Batch> draws(m.numBatches_);
        std::vector<u8> vertices(size_t(m.numVertices_) * 16);
        assert(fread(draws.data(), sizeof(Batch), draws.size(), stdin) == draws.size());
        assert(fread(vertices.data(), 1, vertices.size(), stdin) == vertices.size());
        m.batches_ = draws.data();
        m.vertices_ = vertices.data();
        const auto original = draws;
        m.discardBatchIf(tt::world::legacyTtcDoorMask);
        const auto count = m.numBatches_;
        m.discardBatchIf(tt::world::legacyTtcDoorMask);
        assert(m.numBatches_ == count);
        int removed = -1;
        for (unsigned i = 0; i < original.size(); ++i) {
            auto b = original[i];
            if (tt::world::legacyTtcDoorMask(m, b)) {
                assert(removed == -1);
                removed = int(i);
                b.texture = 0;
                assert(!tt::world::legacyTtcDoorMask(m, b));
                b = original[i];
                auto& color = vertices[16 * b.firstVertex + 12];
                color = 1;
                assert(!tt::world::legacyTtcDoorMask(m, b));
                color = 0;
            } else {
                const unsigned out = i - (removed >= 0);
                assert(out < count && !memcmp(&m.batch(out), &b, sizeof(b)));
            }
        }
        assert(count + size_t(removed >= 0) == original.size());
        printf("%d\n", removed);
    }
    assert(feof(stdin));
}
