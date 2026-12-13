// Exercise production renderer.cpp using a recording citro3d stub. Replay each
// zone at both LODs with all its meshes in view. No claim about a specific camera.
#include "render/renderer.h"
#include <cassert>
#include <vector>
#include <memory>
using namespace tt::render;

void* linearAlloc(size_t n) { return std::malloc(n); }
void linearFree(void* p) { std::free(p); }
namespace tt::mem { void linearLock() {} void linearUnlock() {} }
namespace tt::log { void write(const char*, ...) {} }
Anim::~Anim() = default;
bool Anim::load(const char*) {
    frames_ = this;
    numFrames_ = 1;
    numVertices_ = 3;
    return true;
}
Model::~Model() {
    delete[] textures_;
    delete[] batches_;
    delete[] indices_;
}
static void read(FILE* f, long pos, void* dst, size_t n) {
    assert(fseek(f, pos, SEEK_SET) == 0 && fread(dst, 1, n, f) == n);
}
bool Model::loadFrom(FILE* f, u32 base, const char*, FILE*) {
    u32 h[16];
    read(f, base, h, sizeof(h));
    assert(!memcmp(h, "TTM1", 4));
    numTextures_ = u16(h[2]);
    numBatches_ = u16(h[2] >> 16);
    textures_ = new C3D_Tex[numTextures_];
    for (unsigned i = 0; i < numTextures_; ++i) {
        TexEntry t;
        read(f, base + h[11] + i * sizeof(t), &t, sizeof(t));
        textures_[i].fmt = t.format;
    }
    batches_ = new Batch[numBatches_];
    if (numBatches_) read(f, base + h[12], batches_, numBatches_ * sizeof(Batch));
    vertices_ = this;
    indices_ = new u16[h[4]];
    absoluteIndices_ = true;
    return true;
}
bool Model::load(const char*) {
    vertices_ = this;
    numVertices_ = 3;
    absoluteIndices_ = true;
    numTextures_ = 4;
    textures_ = new C3D_Tex[4]{{1}, {2}, {GPU_A8}, {GPU_A8}};
    numBatches_ = 6;
    batches_ = new Batch[6]{};
    indices_ = new u16[18];
    for (u32 i = 0; i < 6; ++i) {
        auto& b = batches_[i];
        b.texture = i < 4 ? i : 0xffff;
        b.firstIndex = 3 * i;
        b.numIndices = 3;
        b.blend = i % 3;
        b.texSlot = 1;
    }
    return true;
}

struct Draw { C3D_Tex* tex; const u16* indices; u32 count; };
static std::vector<Draw> expected;
static unsigned seen, referenceWrites, referenceSetups;
void C3D_DrawElements(int, u32 count, int, const u16* indices) {
    const Draw& d = expected.at(seen++);
    const bool rgb = d.tex && d.tex->fmt != GPU_A8;
    assert(!d.tex || d.tex == bound);
    assert((!d.indices || d.indices == indices) && d.count == count);
    assert(env.rgb == (rgb ? GPU_TEXTURE0 : GPU_PRIMARY_COLOR));
    assert(env.rgbOp == (rgb ? GPU_MODULATE : GPU_REPLACE));
    assert(env.alpha == (d.tex ? GPU_TEXTURE0 : GPU_PRIMARY_COLOR));
    assert(env.alphaOp == (d.tex ? GPU_MODULATE : GPU_REPLACE));
}
static void submit(Renderer& r, Model& m, int pass, int only = -1, Anim* a = nullptr, float weight = 0,
                   C3D_Tex* shirt = nullptr) {
    ++referenceSetups;
    for (u32 i = 0; i < m.numBatches(); ++i) {
        const auto& b = m.batch(i);
        if (pass && (b.blend == kBlendAlpha) != (pass == 2)) continue;
        if (only >= 0 && only != int(i)) continue;
        auto tex = shirt && b.texSlot == 1 ? shirt : m.texture(b.texture);
        if (expected.empty() || expected.back().tex != tex) ++referenceWrites;
        expected.push_back({tex, m.indices() + b.firstIndex, b.numIndices});
    }
    r.setBlendPass(pass);
    r.setOnlyBatch(only);
    if (a) {
        r.drawMorph(m, *a, 0, 0, weight, {});
        assert(blend == weight);
    } else {
        const C3D_Tex* slots[kTexSlotCount] = {nullptr, shirt};
        r.drawModel(m, {}, nullptr, shirt ? slots : nullptr);
    }
    assert(seen == expected.size());
}
static void eye(Renderer& r, int sign) {
    expected.clear();
    seen = 0;
    env = {};
    bound = nullptr;
    blend = -1;
    r.beginWorld(r.topLeft(), {}, {}, 0, sign);
}
int main(int argc, char** argv) {
    Renderer r;
    assert(r.init());
    Model m;
    Anim a;
    assert(m.load("") && a.load(""));
    for (int sign : {-1, 1}) {
        eye(r, sign);
        submit(r, m, 0, -1, &a, .25f);
        submit(r, m, 0, -1, &a, .25f);
        submit(r, m, 0, -1, &a, .5f);
        for (int pass : {0, 1, 2})
            for (int i = -1; i <= int(m.numBatches()); ++i) submit(r, m, pass, i);
        blend = -1;
        submit(r, m, 0, -1, &a, .5f);
        submit(r, m, 0, 0, nullptr, 0, m.texture(2)); // A8 override
        const float xyz[3][3] = {};
        const u8 rgba[3][4] = {};
        const u16 indices[] = {0, 1, 2};
        expected.push_back({nullptr, nullptr, 3});
        ++referenceWrites;
        ++referenceSetups;
        assert(r.drawAdditive({}, xyz, rgba, 3, indices, 3, false));
        submit(r, m, 0, 0); // same combiner as first draw of next eye
        r.endWorld();
    }
    printf("Stereo: %u ordered draws, morph writes 8 -> %u, combiners %u -> %u, setups %u -> %u\n",
           r.stats().drawCalls, blendWrites, referenceWrites, envWrites, referenceSetups, r.stats().modelsDrawn);
    assert(blendWrites == 6 && referenceWrites > envWrites && referenceSetups > r.stats().modelsDrawn);
    for (bool high : {true, false}) {
        setActiveQuality(false, high);
        for (int sign : {0, -1, 1}) {
            eye(r, sign);
            submit(r, m, 0, -1, &a, .5f);
            submit(r, m, 1, -1);
            r.endWorld();
        }
    }
    r.resetStats();
    referenceSetups = referenceWrites = envWrites = 0;
    for (int arg = 1; arg < argc; ++arg) {
        FILE* f = fopen(argv[arg], "rb");
        assert(f);
        u32 h[16];
        read(f, 0, h, sizeof(h));
        for (int lod : {0, 1}) {
            std::vector<std::unique_ptr<Model>> models;
            for (u32 chunk = 0; chunk < h[3]; ++chunk) {
                u32 c[26];
                read(f, h[7] + sizeof(c) * chunk, c, sizeof(c));
                int offset = lod ? 20 : 3;
                if (!c[offset + 1]) continue;
                models.emplace_back(new Model);
                assert(models.back()->loadFrom(f, c[offset]));
            }
            eye(r, 0);
            for (int pass : {1, 2})
                for (auto& model : models) submit(r, *model, pass);
            r.endWorld();
        }
        fclose(f);
    }
    if (argc > 1)
        printf("%d zones: %u ordered draws, combiners %u -> %u, setups %u -> %u\n",
               argc - 1, r.stats().drawCalls, referenceWrites, envWrites, referenceSetups, r.stats().modelsDrawn);
    r.shutdown();
}
