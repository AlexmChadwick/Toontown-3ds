// Run with tools/perf_test/hidden_replay.sh <data>/zones/*.tsb
#include "exterior_fixture.h"

void Mtx_Identity(C3D_Mtx* m) {
    *m = {};
    m->r[0].x = m->r[1].y = m->r[2].z = m->r[3].w = 1;
}
void Mtx_Translate(C3D_Mtx*, float, float, float, bool) {}

static unsigned submissions;
void tt::render::Renderer::drawExterior(Model& model, const C3D_Mtx&) {
    if (!model.loaded()) return;
    assert(!model.hideCount_ && model.numBatches());
    for (unsigned i = 0; i < model.numBatches(); ++i)
        assert(model.batch(i).numIndices && (model.batch(i).flags & 1));
    ++submissions;
}

// The DNA has small seam overlaps (up to 0.2 units). A larger overlap
// puts two window textures at the same depth across part of the wall.
static void checkJoins(const CogBuildings& cog) {
    for (int i = 0; i < cog.numBlocks_; ++i) {
        const auto& block = cog.blocks_[i];
        for (int j = 0; j < block.numFlats; ++j) {
            const auto* a = cog.flats_[block.firstFlat + j].rows;
            const float width = hypotf(a[0], a[1]);
            assert(width > 0);
            for (int k = 0; k < j; ++k) {
                const auto* b = cog.flats_[block.firstFlat + k].rows;
                if (memcmp(a + 3, b + 3, 3 * sizeof(float)) || a[11] != b[11]) continue;
                const float dx = b[9] - a[9], dy = b[10] - a[10];
                if (fabsf(dx*a[1] - dy*a[0]) > .01f * width) continue;
                const float start = (dx*a[0] + dy*a[1]) / width;
                const float end = start + hypotf(b[0], b[1]);
                assert(std::min(width, end) - std::max(0.f, start) <= .25f);
            }
        }
    }
}

// Loopy Lane block 4 has repeated DNA names. Before the repair, the
// first wall below spanned 20 units and overlapped the next wall by 10.
static void checkFacades(CogBuildings& cog, const std::string& dir) {
    const auto* block = cog.findBlock(4);
    assert(block && block->numFlats == 14);
    const auto* flats = cog.flats_ + block->firstFlat;
    const float* a = flats[8].rows;
    const float* b = flats[13].rows;
    assert(a[9] == -530 && a[10] == 100 && a[0] == 10);
    assert(b[9] == a[9] + a[0] && b[10] == a[10] && b[9] + b[0] == -500);
    for (int i = 0; i < 10; ++i)
        geometry(cog.walls_[i], dir + "suit_wall_" + std::to_string(i) + ".ttm");
    static tt::net::Client client;
    tt::render::Renderer renderer;
    cog.hidden_[0] = block;
    for (int dept = 0; dept < 4; ++dept) {
        geometry(cog.landmarks_[dept], dir + "suit_landmark_" + "clms"[dept] + ".ttm");
        cog.hiddenDept_[0] = dept;
        cog.measureExterior(0, dept, *block);
        for (float side : {-1.f, 1.f}) {
            renderer.eye_ = {-525, 100 + side * 10, 4, 1};
            renderer.frustum_[0] = {0, -side, 0, side * renderer.eye_.y - 1};
            submissions = 0;
            cog.drawFlats(renderer, *block, false);
            unsigned visible = 0;
            for (int j = 0; j < block->numFlats; ++j) {
                const auto& bounds = cog.flatBounds_[block->firstFlat + j];
                if (renderer.inView(bounds)) ++visible;
            }
            assert(visible && submissions == visible);
        }
        renderer.frustum_[0] = {};
        assert(renderer.inView(cog.landmarkBounds_[0]));
        submissions = 0;
        cog.drawSuit(renderer, client, 0, 0);
        assert(submissions == 1);
    }
    puts("Loopy Lane wall joins, both wall sides and all four landmark shells passed");
}

// Reference the original complete three-corner or centroid test, independent
// of the new broad phase. Keep boxes and ownership order both matter.
static bool original(void* user, const float* a, const float* b, const float* c) {
    const auto& cog = *static_cast<const CogBuildings*>(user);
    const float centre[3] = {(a[0]+b[0]+c[0])/3, (a[1]+b[1]+c[1])/3, (a[2]+b[2]+c[2])/3};
    const float* pts[3] = {cog.hideFar_ ? centre : a, b, c};
    const int count = cog.hideFar_ ? 1 : 3;
    for (int h = 0; h < cog.numHidden_; ++h) {
        const auto& block = *cog.hidden_[h];
        bool near = true;
        for (int i = 0; i < count && near; ++i)
            for (int k = 0; k < 3; ++k)
                near = near && pts[i][k] >= block.lo[k] - .1f && pts[i][k] <= block.hi[k] + .1f;
        if (!near) continue;
        bool hide = false;
        for (int i = 0; i < block.numHide + block.numKeep; ++i) {
            if (i >= block.numHide && !hide) break;
            if (i < block.numHide && hide) continue;
            const auto& box = cog.boxes_[block.firstBox + i];
            bool all = true;
            float top = -1e30f;
            for (int p = 0; p < count && all; ++p) {
                float z = 0;
                all = tt::world::inBox(box.rows, box.lo, box.hi, pts[p], &z);
                top = std::max(top, z);
            }
            if (!all) continue;
            if (i >= block.numHide) return false;
            hide = top > .4f;
        }
        if (hide) return true;
    }
    return false;
}

static unsigned cases, nearModels, farModels;
static unsigned long long triangles, omitted;
static unsigned revision = 0;
static void check(CogBuildings& cog, Model& model, bool far) {
    for (int k = 0; k < 3; ++k) {
        cog.hideLo_[k] = 1e30f;
        cog.hideHi_[k] = -1e30f;
        for (int h = 0; h < cog.numHidden_; ++h) {
            cog.hideLo_[k] = std::min(cog.hideLo_[k], cog.hidden_[h]->lo[k]);
            cog.hideHi_[k] = std::max(cog.hideHi_[k], cog.hidden_[h]->hi[k]);
        }
    }
    bool overlap = true;
    for (int k = 0; k < 3; ++k)
        overlap = overlap && model.boundsMin()[k] <= cog.hideHi_[k]+.1f && cog.hideLo_[k]-.1f <= model.boundsMax()[k];
    cog.hideFar_ = far;
    // Build the expected draw list independently of the in-place compactor.
    model.setHidden(0, nullptr, nullptr);
    const auto* v = static_cast<const s16*>(model.vertices());
    unsigned hidden = 0;
    std::vector<u32> counts;
    std::vector<u16> reference;
    for (unsigned i = 0; i < model.numBatches(); ++i) {
        const auto& batch = model.batch(i);
        const auto start = reference.size();
        for (unsigned j = 0; j < batch.numIndices; j += 3) {
            const u16* tri = model.indices() + batch.firstIndex + j;
            float p[3][3];
            for (int c = 0; c < 3; ++c) {
                const auto index = tri[c] + (model.absoluteIndices() ? 0 : batch.firstVertex);
                for (int k = 0; k < 3; ++k)
                    p[c][k] = v[index*8+k] * model.posScale()[k] + model.posOffset()[k];
            }
            if (overlap && original(&cog, p[0], p[1], p[2])) ++hidden;
            else reference.insert(reference.end(), tri, tri + 3);
        }
        counts.push_back(reference.size() - start);
    }
    assert(reference.size() + 3 * hidden == model.numIndices_);
    const auto boundsAt = model.boundsAt_;
    for (bool staged : {true, false}) {
        model.boundsAt_ = staged ? boundsAt : 0;
        cog.hideRevision_ = ++revision;
        CogBuildings::zoneDrawHook(&cog, model, far);
        assert(model.hiddenRevision() == revision && model.hideCount_ == hidden);
        size_t cursor = 0;
        for (unsigned i = 0; i < counts.size(); ++i) {
            const auto& batch = model.batch(i);
            assert(counts[i] == batch.numIndices);
            if (counts[i]) assert(!memcmp(model.indices() + batch.firstIndex, reference.data() + cursor,
                                          counts[i] * sizeof(u16)));
            cursor += counts[i];
        }
        CogBuildings::zoneDrawHook(&cog, model, far);
        assert(model.hideCount_ == hidden);
    }
    model.boundsAt_ = boundsAt;
    ++cases;
    triangles += model.numTriangles();
    omitted += hidden;
}

struct Chunk {
    u32 zone, vis[2], offset, size, pad[15], farOffset, farSize, rest[4];
};
static_assert(sizeof(Chunk) == 104);

static void allocationFailure() {
    for (bool absolute : {false, true}) {
        Model m;
        m.numVertices_ = 4;
        m.vertices_ = calloc(4, 16);
        m.numBatches_ = 1;
        m.batches_ = static_cast<tt::render::Batch*>(calloc(1, sizeof(tt::render::Batch)));
        auto& b = m.batches_[0];
        b.firstVertex = 1;
        b.numVertices = 3;
        b.numIndices = m.numIndices_ = 999*3;
        m.absoluteIndices_ = absolute;
        m.indices_ = static_cast<u16*>(malloc(m.numIndices_*2));
        for (u32 i = 0; i < m.numIndices_; ++i) m.indices_[i] = i%3 + absolute;
        std::vector<u16> original(m.indices_, m.indices_ + m.numIndices_);
        auto hide = [](void*, const float*, const float*, const float*) { return true; };
        tt::render::failAllocation = true;
        assert(!m.setHidden(17, hide, nullptr));
        assert(!tt::render::failAllocation && !m.hiddenRevision() && !m.hideCount_);
        assert(b.numIndices == m.numIndices_ && std::equal(original.begin(), original.end(), m.indices_));
        assert(m.setHidden(17, hide, nullptr) && m.hiddenRevision() == 17);
        assert(m.hideCount_ == 999 && !b.numIndices);
        assert(m.setHidden(0, nullptr, nullptr) && b.numIndices == m.numIndices_);
        assert(std::equal(original.begin(), original.end(), m.indices_));
    }
    puts("Mask allocation failure and retry of revision 17 passed for both index formats");
}

// Split the first two rows from block 4, retaining the original sequence
// of flat bytes. Also try changing only the final block ID.
static void checkPartition(const std::string& path) {
    for (bool split : {true, false}) {
        tt::data::SnapshotBytes input;
        assert(input.read(path.c_str()));
        auto* raw = static_cast<u8*>(input.bytes_);
        std::vector<u8> original;
        size_t pos = 8, block4 = 0, last = 0;
        u16 count;
        memcpy(&count, raw+6, 2);
        for (int i = 0; i < count; ++i) {
            u16 h[5];
            memcpy(h, raw+pos, sizeof(h));
            if (h[0] == 4) block4 = pos;
            last = pos;
            pos += 84;
            original.insert(original.end(), raw+pos, raw+pos+52*h[2]);
            pos += 52*h[2]+72*(h[3]+h[4]);
        }
        assert(block4 && pos == input.size_);
        if (split) {
            std::vector<u8> data(raw, raw+input.size_);
            const size_t boundary = block4+84+104;
            data.insert(data.begin()+boundary, raw+block4, raw+block4+84);
            const u16 prefix[] = {999, 0, 2, 0, 0};
            memcpy(data.data()+block4, prefix, sizeof(prefix));
            ++count;
            memcpy(data.data()+6, &count, 2);
            data[boundary+4] -= 2;
            input.size_ = data.size();
            free(input.bytes_);
            input.bytes_ = malloc(input.size_);
            memcpy(input.bytes_, data.data(), input.size_);
        } else raw[last] ^= 64;
        strcpy(input.path_, "sdmc:/3ds/toontown3ds/data/zones/2200.tsb");
        CogBuildings changed;
        changed.exteriorOk_ = true;
        changed.loadExterior(2200, &input);
        assert(changed.numBlocks_ == count && !memcmp(changed.flats_, original.data(), original.size()));
        changed.unloadExterior();
    }
    puts("Loopy split block and altered last ID kept all flat rows unchanged");
}

static void street(std::string path) {
    const auto base = path.substr(0, path.size() - 4);
    const auto zone = std::stoi(base.substr(base.find_last_of('/') + 1));
    tt::data::SnapshotBytes input;
    assert(input.read(path.c_str()));
    snprintf(input.path_, sizeof(input.path_), "sdmc:/3ds/toontown3ds/data/zones/%d.tsb", zone);
    CogBuildings cog;
    cog.exteriorOk_ = true;
    cog.loadExterior(zone, &input);
    assert(cog.numBlocks_);
    checkJoins(cog);
    // Optionally compare every recovered row to a fresh DNA bake.
    if (const char* fresh = getenv("TT_REBAKED_ZONES")) {
        tt::data::SnapshotBytes rebuilt;
        assert(rebuilt.read((std::string(fresh) + "/" + std::to_string(zone) + ".tsb").c_str()));
        strcpy(rebuilt.path_, input.path_);
        CogBuildings expected;
        expected.exteriorOk_ = true;
        expected.loadExterior(zone, &rebuilt);
        assert(expected.numBlocks_ == cog.numBlocks_);
        for (int i = 0; i < cog.numBlocks_; ++i) {
            const auto& block = cog.blocks_[i];
            assert(block.numFlats == expected.blocks_[i].numFlats);
            for (int j = 0; j < block.numFlats; ++j) {
                const auto& a = cog.flats_[block.firstFlat + j];
                const auto& b = expected.flats_[block.firstFlat + j];
                assert(a.door == b.door && a.wall == b.wall);
                for (int k = 0; k < 12; ++k) assert(fabsf(a.rows[k] - b.rows[k]) < .0001f);
            }
        }
        expected.unloadExterior();
    }
    if (zone == 2200) checkPartition(path);
    if (zone == 2200) checkFacades(cog, base.substr(0, base.find_last_of('/') + 1) + "../cogbldg/");
    FILE* f = fopen((base + ".tz").c_str(), "rb");
    u32 header[16];
    assert(f && fread(header, sizeof(header), 1, f) == 1 && !memcmp(header, "TZ01", 4));
    const unsigned version = header[1] & 0xffff;
    assert(!fseek(f, header[7], SEEK_SET));
    std::vector<Chunk> chunks(header[3]);
    for (auto& chunk : chunks) assert(fread(&chunk, version >= 2 ? 104 : 80, 1, f) == 1);
    for (const Chunk& q : chunks) {
        for (bool far : {false, true}) {
            const u32 off = far ? q.farOffset : q.offset;
            const u32 size = far ? q.farSize : q.size;
            if (!off || !size) continue;
            ModelStaging job;
            assert(job.read(f, off, size, nullptr, true));
            if (version < 3 && !far) job.restoreLegacyGround(zone);
            job.numTextures_ = 0; // GPU upload is not needed for this replay.
            Model model;
            while (job.pump(model, 10000) == ModelStaging::Result::Pending) {}
            assert(model.loaded());
            if (!model.numIndices_) continue;
            assert(model.batchBounds());
            far ? ++farModels : ++nearModels;
            std::vector<u16> pristine(model.indices(), model.indices() + model.numIndices_);
            for (int i = 0; i < cog.numBlocks_; ++i) {
                cog.numHidden_ = 1;
                cog.hidden_[0] = &cog.blocks_[i];
                check(cog, model, far);
            }
            cog.numHidden_ = std::min(cog.numBlocks_, CogBuildings::kMaxHidden);
            for (int i = 0; i < cog.numHidden_; ++i) cog.hidden_[i] = &cog.blocks_[i];
            check(cog, model, far);
            std::reverse(cog.hidden_, cog.hidden_ + cog.numHidden_);
            check(cog, model, far);
            if (zone == 2300) {
                cog.hidden_[0] = cog.findBlock(3);
                cog.hidden_[1] = cog.findBlock(37);
                cog.numHidden_ = 2;
                check(cog, model, far);
                if (q.zone == 2304 || q.zone == 2305 || q.zone == 2311) {
                    constexpr int runs = 100;
                    const auto start = std::clock();
                    for (int j = 0; j < runs; ++j) {
                        cog.hideRevision_ = ++revision;
                        CogBuildings::zoneDrawHook(&cog, model, far);
                    }
                    const double us = (std::clock()-start) * 1e6 / CLOCKS_PER_SEC / runs;
                    printf("%u %s %u/%u hidden, %.1f us/revision\n", q.zone, far ? "far" : "near",
                           model.hideCount_, model.numTriangles(), us);
                }
            }
            cog.numHidden_ = cog.hideRevision_ = 0;
            CogBuildings::zoneDrawHook(&cog, model, far);
            assert(!model.hideCount_ && !memcmp(model.indices(), pristine.data(), pristine.size()*sizeof(u16)));
        }
    }
    fclose(f);
    cog.unloadExterior();
}

int main(int argc, char** argv) {
    assert(argc > 1);
    allocationFailure();
    for (int i = 1; i < argc; ++i) street(argv[i]);
    printf("%d street files, %u near + %u far models, %u cases, %llu triangles, %llu omitted\n",
           argc - 1, nearModels, farModels, cases, triangles, omitted);
}
