// Exercise production renderer.cpp using a recording citro3d stub. Replay each
// zone at both LODs with all its meshes in view. No claim about a specific camera.
#include "render/renderer.h"
#include "render/near_clip.h"
#include "world/sky_profile.h"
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
    numFrames_ = 2;
    frameStride_ = 24;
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
bool Model::load(const char* name) {
    posScale_[0] = 1.f / 30000;
    posScale_[1] = 1.f / 20000;
    posScale_[2] = 1.f / 32767;
    posOffset_[0] = .38323f;
    posOffset_[1] = -0.f;
    posOffset_[2] = -.556f;
    for (int i = 0; i < 3; ++i) {
        boundsMin_[i] = -1.f;
        boundsMax_[i] = 1.f;
    }
    vertices_ = this;
    numVertices_ = 3;
    absoluteIndices_ = true;
    numTextures_ = 4;
    textures_ = new C3D_Tex[4]{{1}, {2}, {GPU_A8}, {GPU_A8}};
    numBatches_ = 6;
    batches_ = new Batch[6]{};
    numIndices_ = 18;
    indices_ = new u16[18];
    if (!strcmp(name, "exterior")) {
        static ClipVertex v[] = {
            {{-100, 0, -32767}, 0, {0, 0}, {0, 0, 0, 255}},
            {{100, 0, -32767}, 0, {100, 0}, {100, 0, 0, 255}},
            {{0, 100, 32767}, 0, {0, 100}, {0, 100, 0, 255}}
        };
        vertices_ = v;
        posOffset_[2] = 0;
        indices_[0] = 0;
        indices_[1] = 1;
        indices_[2] = 2;
    }
    for (u32 i = 0; i < 6; ++i) {
        auto& b = batches_[i];
        b.texture = i < 4 ? i : 0xffff;
        b.firstIndex = 3 * i;
        b.numIndices = 3;
        b.blend = i % 3;
        b.tint = kTintShirt;
        b.texSlot = 1;
    }
    return true;
}

struct Draw { C3D_Tex* tex; const u16* indices; u32 count; };
static std::vector<Draw> expected;
static unsigned seen, referenceWrites, referenceSetups;
void C3D_DrawElements(int, u32 count, int, const u16* indices) {
    usedWords += wordsPerDraw;
    const Draw& d = expected.at(seen++);
    const bool rgb = d.tex && d.tex->fmt != GPU_A8;
    assert(!d.tex || d.tex == bound);
    assert((!d.indices || d.indices == indices) && d.count == count);
    assert(env.rgb == (rgb ? GPU_TEXTURE0 : GPU_PRIMARY_COLOR));
    assert(env.rgbOp == (rgb ? GPU_MODULATE : GPU_REPLACE));
    assert(env.alpha == (d.tex ? GPU_TEXTURE0 : GPU_PRIMARY_COLOR));
    assert(env.alphaOp == (d.tex ? GPU_MODULATE : GPU_REPLACE));
}
static const void* clippedBuffer;
static u32 clippedCount;
void C3D_DrawArrays(int mode, int first, u32 count) {
    assert(mode == GPU_TRIANGLES && !first && activeBuffers.count == 1);
    clippedBuffer = activeBuffers.data[0];
    clippedCount = count;
}

static void submit(Renderer& r, Model& m, int pass, int only = -1, Anim* a = nullptr, float weight = 0,
                   C3D_Tex* shirt = nullptr) {
    ++referenceSetups;
    const auto start = seen;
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
    if (seen != start) assert(activeAttributes == (a ? 5 : 3));
    assert(builtAttributes == 8);
}
static void eye(Renderer& r, int sign) {
    expected.clear();
    seen = 0;
    env = {};
    bound = nullptr;
    blend = -1;
    r.beginWorld(r.topLeft(), {}, {}, 0, sign);
}

static void checkTints(Renderer& r, Model& m, Anim& a) {
    // Mutate one component at the same address. The exact word comparison
    // must agree with memcmp, including signed zeroes and NaN payloads.
    BatchState state;
    u32 bits[4]{};
    float color[4];
    for (unsigned i=0;i<65536;++i) {
        const unsigned p = i % 4;
        bits[p] = i < 4 ? 0x80000000u : i < 8 ? 0 : i < 4096 ? 0x7fc00000u+i : i*2654435761u;
        std::memcpy(color, bits, sizeof(bits));
        const bool changed = !state.tintValid || std::memcmp(state.tint,color,sizeof(color));
        assert(state.uploadTint(color) == changed);
        assert(!state.uploadTint(color));
        assert(!std::memcmp(state.tint, color, sizeof(color)));
    }
    Tints palette{};
    float* shirt = palette.rgba[kTintShirt];
    const float white[4] = {1,1,1,1}, shadow[4] = {-0.f,0,0,.5f};
    for (int sign : {-1,1}) {
        eye(r, sign);
        r.setBlendPass(0);
        r.setOnlyBatch(0);
        auto draw = [&](bool morph, bool base, const float* tint, bool write) {
            const auto before = tintWrites;
            expected.push_back({m.texture(0), m.indices(), 3});
            const auto* t = base ? nullptr : &palette;
            if (morph) r.drawMorph(m,a,0,1,.5f,{},t);
            else r.drawModel(m,{},t);
            assert(tintWrites == before+write && !std::memcmp(lastTint,tint,sizeof(lastTint)));
        };
        r.setBaseTint(1,1,1,1);
        draw(false,true,white,true);
        draw(false,true,white,false);
        r.setBaseTint(-0.f,0,0,.5f);
        draw(false,true,shadow,true);
        r.setBaseTint(-0.f,0,0,.5f);
        draw(false,true,shadow,false);
        draw(true,true,shadow,true);
        std::memcpy(shirt,shadow,sizeof(shadow));
        draw(true,false,shirt,false);
        shirt[0]=0;
        draw(true,false,shirt,true);
        draw(true,true,shadow,true);
        draw(false,true,shadow,true);
        const float xyz[3][3] = {};
        const u8 rgba[3][4] = {};
        const u16 indices[] = {0, 1, 2};
        expected.push_back({nullptr, nullptr, 3});
        assert(r.drawAdditive({}, xyz, rgba, 3, indices, 3, false));
        draw(false,true,shadow,true);
        assert(seen == expected.size());
        r.endWorld();
    }
    r.setBaseTint(1,1,1,1);
    puts("Tint: 65536 bitwise material changes, stereo base, palette and additive transitions checked");
}

static void checkMorphBuffers(Renderer& r) {
    Model parts[3];
    Anim clips[12][3];
    for (auto& m : parts) assert(m.load(""));
    for (auto& pose : clips) for (auto& a : pose) assert(a.load(""));
    for (int sign : {-1, 1}) {
        eye(r, sign);
        r.setOnlyBatch(0);
        r.setBlendPass(0);
        const auto adds = bufferAdds, restores = bufferRestores;
        auto draw = [&](int model, Anim& a, int first, int second, bool shared, float weight) {
            auto& m = parts[model];
            expected.push_back({m.texture(0), m.indices(), 3});
            r.drawMorph(m, a, first, second, weight, {}, nullptr, nullptr, shared);
            assert(seen == expected.size() && activeAttributes == 5 && blend == weight);
            assert(activeBuffers.count == 3 && activeBuffers.data[0] == m.vertices());
            assert(activeBuffers.data[1] == a.frame(first) && activeBuffers.data[2] == a.frame(second));
        };
        // Eleven independent stream slots, then a resident three-part pose.
        for (int actor=0;actor<64;++actor)
            for (int p=0;p<3;++p)
                draw(p,clips[actor<11 ? actor : 11][p],0,1,actor>=11,actor/64.f);
        assert(bufferAdds-adds == 12*3*3 && bufferRestores-restores == 52*3);
        // A new blend alone preserves the binding. Changing either key
        // or the base vertices must bind all three addresses correctly.
        const auto last = bufferAdds;
        auto& a = clips[11][2];
        draw(2,a,0,1,true,.5f);
        assert(bufferAdds == last && bufferRestores-restores == 52*3);
        draw(2,a,0,0,true,.25f);
        draw(2,a,1,0,true,.75f);
        draw(1,a,1,0,true,.5f);
        draw(2,a,0,1,true,.75f);
        assert(bufferAdds == last+12);
        submit(r, parts[2], 0, 0);
        assert(activeBuffers.count == 1 && activeBuffers.data[0] == parts[2].vertices());
        draw(2,a,0,1,true,.25f);
        assert(bufferRestores-restores == 52*3+1);
        r.endWorld();
    }
    puts("Morph: 64 three-part poses per eye, descriptor additions 576 -> 108, buffer keys and mode switches checked");
}

// An identity world with no bounds follows the full matrix path. Compare
// every bit against a staged zone draw, including zeros and off-axis eyes.
static void checkZone(Renderer& r, Model& m) {
    C3D_Mtx identity;
    Mtx_Identity(&identity);
    const BatchBounds away{{15, 15, 15}, {16, 16, 16}};
    for (bool fast : {false, true}) for (int sign : {0, -1, 1}) {
        BatchBounds boxes[6]{};
        setActiveQuality(false, fast);
        for (unsigned k = 0; k < 128; ++k) {
            Mtx_Identity(&testView);
            Mtx_Identity(&testProjection);
            testProjection.r[1].z = sign * .015f;
            for (unsigned j = 0; j < 3; ++j) {
                auto& row = testView.r[j];
                row.x = (k & 1 ? -1.f : 1.f) * (k & 8 ? 0.f : .1234f * (j + 1));
                row.y = (k & 2 ? -1.f : 1.f) * (k & 16 ? 0.f : .73456f);
                row.z = (k & 4 ? -1.f : 1.f) * (k & 32 ? 0.f : .54321f);
                row.w = (k & 64) ? -.012f : .012f;
                row.c[3 - j] += (k & 1 ? -1.f : 1.f);
            }
            eye(r, sign);
            r.setOnlyBatch(0);
            r.setBlendPass(0);
            expected.push_back({m.texture(0), m.indices(), 3});
            r.drawModel(m, identity);
            const C3D_Mtx ref = uploadedMatrix;
            const auto products = matrixProducts, vectors = vectorProducts;
            uploadedMatrix = {};
            expected.push_back({m.texture(0), m.indices(), 3});
            r.drawModel(m, identity, nullptr, nullptr, boxes);
            assert(!std::memcmp(ref.m, uploadedMatrix.m, sizeof(ref.m)));
            assert(seen == expected.size() && products == matrixProducts && vectors == vectorProducts);
            r.endWorld();
        }
        Mtx_Identity(&testView);
        Mtx_Identity(&testProjection);
        eye(r, sign);
        r.setOnlyBatch(-1);
        r.setBlendPass(1);
        for (auto& b : boxes) b = away;
        boxes[2] = {}; // visible only in the blended pass
        r.resetStats();
        r.drawModel(m, identity, nullptr, nullptr, boxes);
        assert(!seen && !r.stats().uniformUploads && !r.stats().bufferBinds && r.stats().modelsCulled == 1);
        r.setBlendPass(2);
        expected.push_back({m.texture(2), m.indices() + 6, 3});
        r.drawModel(m, identity, nullptr, nullptr, boxes);
        assert(seen == 1);
        r.setBlendPass(1);
        boxes[3] = {};
        expected.push_back({m.texture(3), m.indices() + 9, 3});
        r.drawModel(m, identity, nullptr, nullptr, boxes);
        assert(seen == 2);
        r.setOnlyBatch(0);
        C3D_Mtx placed = identity;
        placed.r[0].w = .125f;
        expected.push_back({m.texture(0), m.indices(), 3});
        r.drawModel(m, placed, nullptr, nullptr, boxes); // never use world-space bounds after placement
        assert(seen == 3);
        const auto placedView = uploadedMatrix;
        expected.push_back({m.texture(0), m.indices(), 3});
        r.drawModel(m, placed);
        assert(seen == 4 && !std::memcmp(placedView.m, uploadedMatrix.m, sizeof(placedView.m)));
        boxes[0] = {};
        usedWords = commandWords - 1;
        r.drawModel(m, identity, nullptr, nullptr, boxes);
        assert(seen == 4 && r.stats().modelsSkipped == 1);
        // A single model crosses the reserve in its first batch. Stop
        // before its second draw, then resume on the very next frame.
        r.setOnlyBatch(-1);
        r.setBlendPass(0);
        usedWords = commandWords - 80 * 1024 / 4 - 1;
        wordsPerDraw = 1;
        expected.push_back({m.texture(0), m.indices(), 3});
        r.drawModel(m, identity);
        assert(seen == 5 && r.stats().modelsSkipped == 2);
        usedWords = wordsPerDraw = 0;
        r.setOnlyBatch(0);
        expected.push_back({m.texture(0), m.indices(), 3});
        r.drawModel(m, identity);
        assert(seen == 6 && r.stats().modelsSkipped == 2);
        r.setOnlyBatch(2, 2);
        expected.push_back({m.texture(2), m.indices() + 6, 3});
        expected.push_back({m.texture(3), m.indices() + 9, 3});
        const auto models = r.stats().modelsDrawn;
        r.drawModel(m, identity);
        assert(seen == 8 && r.stats().modelsDrawn == models + 1);
        r.setBlendPass(1);
        expected.push_back({m.texture(3), m.indices() + 9, 3});
        r.drawModel(m, identity);
        r.setBlendPass(2);
        expected.push_back({m.texture(2), m.indices() + 6, 3});
        r.drawModel(m, identity);
        r.setBlendPass(0);
        r.setOnlyBatch(2, UINT32_MAX);
        r.drawModel(m, identity);
        r.setOnlyBatch(2, 0);
        r.drawModel(m, identity);
        assert(seen == 10);
        r.setOnlyBatch(2, 2);
        usedWords = commandWords - 80 * 1024 / 4 - 1;
        wordsPerDraw = 1;
        expected.push_back({m.texture(2), m.indices() + 6, 3});
        r.drawModel(m, identity);
        assert(seen == 11 && r.stats().modelsSkipped == 3);
        usedWords = wordsPerDraw = 0;
        r.setOnlyBatch(-1);
        r.endWorld();
    }
    puts("Zone: 768 bit-identical matrices, no general products on staged identity path, "
         "empty passes, placement and command limit checked");
}

static void checkStreetFog(Renderer& r) {
    using namespace tt::world;
    for (bool newer : {false, true}) for (bool fast : {false, true}) {
        setActiveQuality(newer, fast);
        auto enter = [&](unsigned zone, const char* name, u32 rgb, float far = 0) {
            const auto* sky = skyFor(zone);
            assert(sky && !strcmp(sky->name, name));
            assert(sky->world == (zone == 12000 || zone == 13000));
            assert(cameraFar(zone) == far);
            setPlaceFar(cameraFar(zone));
            r.setFarPlane(0);
            assert(r.farPlane() == (far ? far + 80 : baseQuality().farPlane));
            const auto* h = sky->horizon;
            const float hz[] = {h[0]/255.f, h[1]/255.f, h[2]/255.f};
            r.setBackground(rgb << 8 | 255);
            r.applyPlaceFog(hz, false, false);
            for (int sign : {-1, 1}) {
                eye(r, sign);
                assert(clearColor == (rgb << 8 | 255));
                assert(fogMode == (far ? GPU_NO_FOG : GPU_FOG));
                if (!far) assert(fogColor == ((rgb & 255) << 16 | (rgb & 0xff00) | rgb >> 16));
                r.endWorld();
            }
        };
        // White fog belongs to the Dock playground. The street keeps its
        // grey dome and resumes distance fog even when the model is reused.
        const float grey[] = {.69f, .72f, .78f};
        r.setFog(.8f, .8f, .8f, 0, 400);
        r.applyPlaceFog(grey, false, true);
        eye(r, 0);
        assert(fogMode == GPU_FOG && clearColor == 0xccccccff);
        r.endWorld();
        enter(1127, "br", 0xb0b7c7);
        enter(2340, "tt", 0xa2ccf4);
        enter(1301, "br", 0xb0b7c7);
        enter(3101, "br", 0xb0b7c7);
        enter(1201, "br", 0xb0b7c7);
        enter(5242, "tt", 0xa2ccf4);
        enter(5138, "tt", 0xa2ccf4);
        enter(2131, "tt", 0xa2ccf4);
        enter(2201, "tt", 0xa2ccf4);
        enter(4101, "mm", 0xfbd87e);
        enter(3201, "br", 0xb0b7c7);
        enter(4201, "mm", 0xfbd87e);
        enter(4301, "mm", 0xfbd87e);
        enter(9150, "dl", 0x4a5182);
        enter(12000, "hq12000", 0x050404, 2000);
        enter(9252, "dl", 0x4a5182);
        enter(13000, "hq13000", 0x2d2c2c, 3000);
        enter(3326, "br", 0xb0b7c7);
        enter(11000, "cog", 0x585858, 900);
        enter(5316, "tt", 0xa2ccf4);
        r.applyPlaceFog(grey, true, false);
        assert(!r.fogEnabled());
    }
}

static void checkDetailRange(Renderer& r) {
    // Right-handed Mtx_PerspTilt uses reverse depth. Near is z=-w, far
    // is z=0. An identity projection would never catch swapping them.
    const BatchBounds close{{-2,-2,-15}, {2,2,-5}};
    const BatchBounds crosses{{-2,-2,-380}, {2,2,-319}};
    const BatchBounds far{{-2,-2,-401}, {2,2,-399}};
    for (bool isNew : {false,true}) for (bool high : {false,true}) {
        setActiveQuality(isNew, high);
        const auto& q = activeQuality();
        const float n = 1, f = q.farPlane;
        Mtx_Identity(&testView);
        testProjection.r[0] = FVec4_New(0, 2.75f, 0, 0);
        testProjection.r[1] = FVec4_New(-1.65f, 0, 0, 0);
        testProjection.r[2] = FVec4_New(0, 0, n/(n-f), n*f/(n-f));
        testProjection.r[3] = FVec4_New(0, 0, -1, 0);
        r.setFog(.6f, .7f, .8f, q.fogStart, q.fogEnd);
        for (int sign : {-1,0,1}) {
            r.beginWorld(r.topLeft(), {}, {}, 1, sign);
            // A tunnel lip can straddle the eye. Reject a sphere wholly
            // before the near plane, but retain even a small intersection.
            static_assert(Renderer::kNear == 1.f);
            assert(!r.inView(FVec4_New(0, 0, -.74f, 1), .25f));
            assert(r.inView(FVec4_New(0, 0, -.76f, 1), .25f));
            assert(r.inView(BatchBounds{{-.1f,-.1f,-1.01f}, {.1f,.1f,.1f}}));
            assert(r.inView(close) && r.inView(crosses) && r.inView(far));
            assert(r.inDetailRange(close) && r.inDetailRange(crosses));
            assert(r.inDetailRange(far) == !q.fast);
            r.endWorld();
        }
        r.clearFog();
        eye(r, 0);
        assert(r.inDetailRange(far));
        r.endWorld();
    }
    puts("Street elevator detail: reverse depth, mono, both eyes, fog and four quality profiles passed");
}

static void checkExterior(Renderer& r) {
    // A cut within a fraction of a quantization step merges one
    // intersection with the origin. Either fan half can be the survivor.
    ClipVertex thin[3]{}, result[6];
    thin[1].pos[0] = 10;
    thin[2].pos[0] = -10;
    thin[2].pos[1] = 10;
    for (int sign : {1, -1}) {
        assert(clipTriangle(FVec4_New(1,0,0,.01f), thin, result) == 3);
        const auto *a = result[0].pos, *b = result[1].pos, *c = result[2].pos;
        assert(sign*((b[0]-a[0])*(c[1]-a[1]) - (b[1]-a[1])*(c[0]-a[0])) > 0);
        std::swap(thin[0], thin[1]);
    }
    thin[2].pos[1] = 0;
    assert(!clipTriangle(FVec4_New(0,0,1,0), thin, result));
    thin[0].pos[0] = thin[0].pos[1] = thin[1].pos[1] = thin[2].pos[0] = -32768;
    thin[1].pos[0] = thin[2].pos[1] = 32767;
    assert(clipTriangle(FVec4_New(0,0,1,0), thin, result) == 3);
    // Every combination of inside, outside and exactly on the plane.
    for (int a = -1; a <= 1; ++a) for (int b = -1; b <= 1; ++b) for (int c = -1; c <= 1; ++c) {
        ClipVertex in[3]{}, out[6];
        in[1].pos[0] = in[2].pos[1] = 100;
        in[0].pos[2] = a;
        in[1].pos[2] = b;
        in[2].pos[2] = c;
        const auto n = clipTriangle(FVec4_New(0, 0, 1, 0), in, out);
        const int inside = (a > 0) + (b > 0) + (c > 0);
        const int outside = (a < 0) + (b < 0) + (c < 0);
        assert(n == (!outside ? 3u : !inside ? 0u : inside == 2 ? 6u : 3u));
        for (unsigned k = 0; k < n; ++k) assert(out[k].pos[2] >= 0);
        for (unsigned k = 0; k < n; k += 3) {
            const auto *p = out[k].pos, *q = out[k+1].pos, *v = out[k+2].pos;
            assert((q[0]-p[0])*(v[1]-p[1]) > (v[0]-p[0])*(q[1]-p[1]));
        }
    }
    Model m;
    assert(m.load("exterior"));
    m.makeTwoSided();
    m.ensureDecalLayer();
    r.setOnlyBatch(0);
    r.setBlendPass(0);
    // Use the reversed projection from checkDetailRange. The third corner
    // crosses the eye, and the near plane cuts both edges in half.
    for (bool fast : {true, false}) {
        setActiveQuality(false, fast);
        const void* left = nullptr;
        ClipVertex saved[6];
        for (int sign : {0, -1, 1}) {
            expected.clear();
            seen = clippedCount = 0;
            r.beginWorld(r.topLeft(), {}, {}, 1, sign);
            C3D_Mtx world;
            Mtx_Identity(&world);
            world.r[2].z = 20;
            world.r[2].w = -1.03125f;
            r.drawExterior(m, world);
            assert(activeCull == GPU_CULL_NONE);
            assert(clippedCount == 6 && depthBias > 0 && bound == m.texture(0));
            ClipVertex v[6];
            memcpy(v, clippedBuffer, sizeof(v));
            for (const auto& p : v) assert(p.pos[2] <= 0 && p.rgba[3] == 255);
            assert(v[0].pos[0] == -50 && v[0].uv[1] == 50 && v[0].rgba[1] == 50);
            assert(v[5].pos[0] == 50 && v[5].uv[0] == 50 && v[5].rgba[0] == 50);
            if (sign == -1) {
                left = clippedBuffer;
                memcpy(saved, v, sizeof(v));
            } else if (sign == 1) {
                assert(left == clippedBuffer && !memcmp(left, saved, sizeof(saved)));
                // A different placement of this same shared model needs a new run.
                world.r[2].w += 5;
                r.drawExterior(m, world);
                assert(left != clippedBuffer && !memcmp(left, saved, sizeof(saved)));
            }
            clippedCount = 0;
            world.r[2].w = 30;
            r.drawExterior(m, world);
            assert(!clippedCount && !seen);
            world.r[2].w = -30;
            expected.push_back({m.texture(0), m.indices(), 3});
            r.drawExterior(m, world);
            assert(!clippedCount && seen == 1 && activeBuffers.data[0] == m.vertices());
            assert(activeCull == GPU_CULL_NONE);
            Model street;
            assert(street.load("street"));
            expected.push_back({street.texture(0), street.indices(), 3});
            r.drawModel(street, world);
            assert(seen == 2 && activeCull == GPU_CULL_BACK_CCW);
            r.endWorld();
        }
    }
    // Exhaust the placement table during planning. No GPU call can
    // escape a failed plan. A fresh frame can use the ring again.
    eye(r, 0);
    C3D_Mtx world;
    Mtx_Identity(&world);
    world.r[2].z = 20;
    const auto skipped = r.stats().modelsSkipped;
    r.beginExteriorPlan();
    clippedCount = 0;
    for (int i = 0; i < 700; ++i) {
        world.r[2].w = -2.f - i * .001f;
        r.drawExterior(m, world);
    }
    assert(!r.endExteriorPlan() && !clippedCount && r.stats().modelsSkipped == skipped);
    r.endWorld();
    eye(r, 0);
    clippedCount = 0;
    r.drawExterior(m, world);
    assert(clippedCount == 6);
    r.endWorld();
    puts("Exterior clipping: near crossing, stereo scratch, decal bias and indexed restore passed");
}

int main(int argc, char** argv) {
    Mtx_Identity(&testView);
    Mtx_Identity(&testProjection);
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
    checkTints(r,m,a);
    checkMorphBuffers(r);
    checkZone(r, m);
    checkStreetFog(r);
    checkDetailRange(r);
    checkExterior(r);
    r.shutdown();
}
