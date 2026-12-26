// Host test for battle fx: projectile arcs, movie timing tables, splat variants, and gag atlas.
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <limits>

#include "world/battle_fx.h"
#include "world/battle_hands.h"
#include "audio/sfx_stage.h"

namespace tt::audio {
static SfxStage preview;
static unsigned cancellations;
bool preparedSfx(const char* path, bool*) { return !std::strcmp(path, preview.path); }
void cancelPreparedSfx() {
    ++cancellations;
    preview.release();
}
}

namespace {

constexpr float kEps = 0.001f;

bool approx(float a, float b, float eps = kEps) {
    return std::fabs(a - b) <= eps;
}

struct HandFixture {
    static inline int reads = 0;
    static inline bool missing = false;
    bool ready = false;
    bool loaded() const { return ready; }
    void unload() { ready = false; }
    bool load(const char* path) {
        assert(!ready);
        ++reads;
        assert(std::strstr(path, "sdmc:/3ds/toontown3ds/data/toon/torso_") == path);
        assert(std::strstr(path, "_500_sound.jnt"));
        ready = !missing;
        return ready;
    }
};

void testBattleHands() {
    using namespace tt::world;
    BattleHands<HandFixture> hands;
    const char* torso = "torso_ms_500";
    for (auto anim : {kAnimNeutral, kAnimWalk, kAnimRun, kAnimCount})
        assert(!hands.get(torso, anim, 100, 100));
    assert(HandFixture::reads == 0);

    // The next frame has the correct pose. Another attack and both eyes reuse it.
    const auto* first = hands.get(torso, kAnimSound, 100, 133);
    assert(first && hands.get(torso, kAnimSound, 100, 133) == first);
    assert(hands.get(torso, kAnimSound, 4000, 4033) == first);
    assert(HandFixture::reads == 1);

    HandFixture::missing = true;
    for (int frame = 0; frame < 75; ++frame)
        for (int eye = 0; eye < 2; ++eye)
            assert(!hands.get("torso_md_500", kAnimSound, 4000, 4033 + frame * 33));
    assert(HandFixture::reads == 2);
    HandFixture::missing = false;
    assert(hands.get("torso_md_500", kAnimSound, 8000, 8033));
    assert(HandFixture::reads == 3);

    // Fill the four remaining slots, refresh the first, then replace the oldest.
    const char* others[] = {"torso_ss_500", "torso_sd_500", "torso_ls_500", "torso_ld_500"};
    for (auto key : others) assert(hands.get(key, kAnimSound, 9000, 9033));
    assert(hands.get(torso, kAnimSound, 10000, 10033) == first);
    assert(hands.get("torso_m_500", kAnimSound, 11000, 11033));
    assert(hands.get(torso, kAnimSound, 12000, 12033) == first);
    assert(HandFixture::reads == 8);
    assert(hands.get("torso_md_500", kAnimSound, 13000, 13033));
    assert(HandFixture::reads == 9);
    hands.clear();
    assert(!first->loaded());
    printf("  Battle hand track cache tests passed.\n");
}

void testHandSampling() {
    tt::world::JntTrack track;
    C3D_Mtx m{};
    assert(!track.sample(0, 0, &m));
    float keys[3 * 2 * 12];
    for (int i = 0; i < 72; ++i) keys[i] = float(i);
    track.data = keys;
    track.jointCount = 2;
    assert(!track.sample(0, 0, &m));
    track.frameCount = 3;
    assert(!track.sample(-1, 0, &m) && !track.sample(2, 0, &m));
    assert(!track.sample(1, 0, nullptr));
    auto check = [&](float seconds, float base) {
        assert(track.sample(1, seconds, &m));
        for (int row = 0; row < 3; ++row) {
            const auto& r = m.r[row];
            const float x = base + 4 * row;
            assert(r.x == x && r.y == x+1 && r.z == x+2 && r.w == x+3);
        }
        assert(!m.r[3].x && !m.r[3].y && !m.r[3].z && m.r[3].w == 1);
    };
    check(-1, 12);
    check(NAN, 12);
    check(INFINITY, 12);
    check(.125f, 48);
    check(.25f, 60);
    check(std::numeric_limits<float>::max(), 60);
    track.frameCount = 1;
    check(.125f, 12);
}

void testHandRates() {
    // One JNT1 frame, two hands. Only the rate changes between loads.
    unsigned char bytes[128 + 96] = {'J', 'N', 'T', '1', 1, 0, 2, 0, 1, 0, 0, 0,
                                    0, 0, 0, 0, 128, 0, 0, 0, 96, 0, 0, 0, 32};
    char path[] = "/tmp/tt_battle_fps_XXXXXX";
    FILE* file = fdopen(mkstemp(path), "wb");
    assert(file);
    tt::world::JntTrack track;
    using Limits = std::numeric_limits<float>;
    for (float fps : {12.0f, 0.0f, -1.0f, Limits::infinity(), -Limits::infinity(),
                      Limits::quiet_NaN(), Limits::max(), 12.0f}) {
        std::memcpy(bytes + 12, &fps, sizeof(fps));
        std::rewind(file);
        assert(std::fwrite(bytes, 1, sizeof(bytes), file) == sizeof(bytes));
        assert(std::fflush(file) == 0);
        assert(track.load(path) == (fps == 12.0f));
        assert(track.loaded() == (fps == 12.0f));
    }
    track.unload();
    std::fclose(file);
    std::remove(path);
}

void testHandExtents() {
    constexpr uint32_t frames = 700;
    unsigned char bytes[128 + 96 * frames] = {'J', 'N', 'T', '1', 1, 0, 2, 0};
    const float rate = 12.0f;
    const uint32_t stride = 96;
    std::memcpy(bytes + 12, &rate, sizeof(rate));
    std::memcpy(bytes + 20, &stride, sizeof(stride));
    char path[] = "/tmp/tt_battle_extents_XXXXXX";
    FILE* file = fdopen(mkstemp(path), "wb");
    assert(file);
    tt::world::JntTrack track;
    auto load = [&](uint32_t names, uint32_t data, uint32_t count = 1, size_t size = 352) {
        std::memcpy(bytes + 8, &count, sizeof(count));
        std::memcpy(bytes + 16, &data, sizeof(data));
        std::memcpy(bytes + 24, &names, sizeof(names));
        std::rewind(file);
        assert(std::fwrite(bytes, 1, size, file) == size);
        assert(std::fflush(file) == 0);
        const bool ok = track.load(path);
        assert(track.loaded() == ok);
        return ok;
    };

    const float sample = 3.5f;
    std::memcpy(bytes + 64, "left", 5);
    std::memcpy(bytes + 256, &sample, sizeof(sample));
    assert(load(64, 256) && track.joint("left") == 0 && track.data[0] == sample);
    assert(load(128, 32)); // samples end exactly at the table
    assert(!load(31, 128) && !load(128, 31)); // header overlap
    assert(!load(32, 95) && !load(127, 32)); // either section overlaps the other
    assert(!load(UINT32_MAX - 31, 128) && !load(32, UINT32_MAX - 31));
    assert(!load(32, 128, UINT32_MAX) && !load(32, 128, UINT32_MAX / stride));
    assert(!load(32, 128, frames)); // short file claiming more than 64 KiB
    assert(load(32, 128, frames, sizeof(bytes)) && track.frameCount == frames);
    track.unload();
    std::fclose(file);
    std::remove(path);
}

// Optional baked JNT1 paths exercise the same loader used on the console.
void testBakedHands(const char* path) {
    tt::world::JntTrack track;
    assert(track.load(path));
    assert(track.jointCount == 2 && track.frameStride == 96 && track.dataOffset == 128);
    assert(track.joint("def_joint_left_hold") == 0);
    assert(track.joint("def_joint_right_hold") == 1);
    FILE* f = std::fopen(path, "rb");
    assert(f && std::fseek(f, 128, SEEK_SET) == 0);
    for (uint32_t i = 0; i < track.frameCount; ++i) {
        float frame[24];
        assert(std::fread(frame, sizeof(frame), 1, f) == 1);
        assert(!std::memcmp(track.data + i * 24, frame, sizeof(frame)));
    }
    assert(std::fgetc(f) == EOF);
    std::fclose(f);
    track.unload();
    assert(!track.loaded());
}

void testProjectileArc() {
    printf("Testing projectile arc math...\n");

    tt::world::ProjectileArc arc;
    arc.x0 = 0.0f; arc.y0 = -6.0f; arc.z0 = 2.0f;
    arc.x1 = 0.0f; arc.y1 = 5.0f;  arc.z1 = 3.0f;
    arc.maxHeight = 3.0f;
    arc.startMs = 1000;
    arc.hitMs = 1300;

    // 1. Alpha clamping
    assert(approx(arc.alpha(900), 0.0f));
    assert(approx(arc.alpha(1000), 0.0f));
    assert(approx(arc.alpha(1150), 0.5f));
    assert(approx(arc.alpha(1300), 1.0f));
    assert(approx(arc.alpha(1400), 1.0f));

    // 2. Completion flag
    assert(!arc.done(900));
    assert(!arc.done(1000));
    assert(!arc.done(1150));
    assert(!arc.done(1299));
    assert(arc.done(1300));
    assert(arc.done(1400));

    // 3. Start position
    float x = 0, y = 0, z = 0, heading = 0, pitch = 0;
    arc.sample(1000, &x, &y, &z, &heading, &pitch);
    assert(approx(x, arc.x0));
    assert(approx(y, arc.y0));
    assert(approx(z, arc.z0));
    assert(pitch > 0.0f); // ascending at start

    // 4. Hit position
    arc.sample(1300, &x, &y, &z, &heading, &pitch);
    assert(approx(x, arc.x1));
    assert(approx(y, arc.y1));
    assert(approx(z, arc.z1));
    assert(pitch < 0.0f); // descending at hit

    // 5. Apex at midpoint (alpha = 0.5)
    arc.sample(1150, &x, &y, &z, &heading, &pitch);
    assert(approx(x, 0.5f * (arc.x0 + arc.x1)));
    assert(approx(y, 0.5f * (arc.y0 + arc.y1)));
    const float expectedZ = 0.5f * (arc.z0 + arc.z1) + arc.maxHeight;
    assert(approx(z, expectedZ));
    // At alpha=0.5 with equal z, pitch is 0. With z1-z0=1 over 11 units, slight offset:
    assert(std::fabs(pitch) < 10.0f);

    // 6. Tangent heading points along flight direction (+Y -> heading ~0 deg)
    assert(std::fabs(heading) < 1.0f);

    printf("  Projectile arc tests passed.\n");
}

void testProjectileSounds() {
    using namespace tt::world;
    using tt::audio::preview;
    using tt::audio::cancellations;
    struct Output {
        unsigned plays = 0;
        const char* last = nullptr;
        bool queued(const char* cue) const {
            char path[80];
            std::snprintf(path, sizeof(path), "sdmc:/3ds/toontown3ds/data/audio/%s.tsnd", cue);
            return tt::audio::preparedSfx(path);
        }
        void prepareCue(const char* cue) {
            char path[80];
            std::snprintf(path, sizeof(path), "sdmc:/3ds/toontown3ds/data/audio/%s.tsnd", cue);
            preview.queue(path);
        }
        void playCue(const char* cue) {
            ++plays;
            last = cue;
            if (queued(cue)) preview.release();
        }
    };
    ProjectileSounds sounds;
    for (int track : {4, 5}) {
        for (int level = 0; level < 7; ++level) {
            Output fx;
            const auto timing = getMovieTiming(track, level);
            ProjectileArc arc;
            arc.startMs = timing.releaseMs;
            arc.hitMs = timing.hitMs;
            const char* release = track == 4 ? "pie_throw" : level == 0 ? "squirt_flower_hit" :
                                  level == 1 ? "squirt_glass_hit" : "squirt_gun_hit";
            sounds.begin(fx, track, level);
            sounds.update(fx, track, level, arc, arc.startMs - 1);
            assert(!fx.plays && fx.queued(release));
            sounds.update(fx, track, level, arc, arc.startMs);
            assert(fx.plays == 1 && !strcmp(fx.last, release));
            sounds.update(fx, track, level, arc, arc.startMs + 1);
            assert(fx.plays == 1);
            if (track == 4) {
                const char* impact = level == 0 ? "throw_tart_hit" : "throw_slice_hit";
                assert(fx.queued(impact));
                fx.playCue(ProjectileSounds::throwHit(level));
                sounds.finishImpact(level);
                assert(fx.plays == 2 && !strcmp(fx.last, impact));
            }
            assert(!preview.path[0] && !cancellations);
        }
    }
    Output fx;
    ProjectileArc arc;
    arc.startMs = 2700;
    arc.hitMs = 3000;
    for (auto other : {"earlier", "throw_tart_hit"}) {
        fx.prepareCue(other);
        sounds.begin(fx, 4, 0);
        sounds.update(fx, 4, 0, arc, 2700);
        sounds.finishImpact(0);
        assert(fx.queued(other) && !cancellations);
        preview.release();
    }
    sounds.begin(fx, 4, 0);
    sounds.update(fx, 4, 0, arc, 2700);
    fx.playCue("throw_miss");
    sounds.finishImpact(0);
    assert(cancellations == 1 && !preview.path[0]);
    sounds.begin(fx, 4, 0);
    sounds.update(fx, 4, 0, arc, 2700);
    sounds.update(fx, 4, 0, arc, 3000); // no impact callback
    assert(cancellations == 2 && !preview.path[0]);
    sounds.begin(fx, 4, 0);
    sounds.update(fx, 4, 0, arc, 2950); // too late to prepare
    assert(!preview.path[0]);
    printf("  Projectile sound timing and shared preview ownership passed.\n");
}

void testMovieTimings() {
    printf("Testing movie timing tables...\n");

    // Throw (track 4): MovieThrow upstream timing (release 2.7s, hit 3.0s)
    const auto throwTiming = tt::world::getMovieTiming(4, 0);
    assert(throwTiming.releaseMs == 2700);
    assert(throwTiming.hitMs == 3000);
    assert(throwTiming.durMs >= 3300);
    assert(throwTiming.hitMs > throwTiming.releaseMs);
    assert(throwTiming.hitMs - throwTiming.releaseMs == 300);

    // Squirt (track 5): MovieSquirt upstream timing (spray 2.5s, hit 2.7s)
    const auto squirtTiming = tt::world::getMovieTiming(5, 0);
    assert(squirtTiming.releaseMs == 2500);
    assert(squirtTiming.hitMs == 2700);
    assert(squirtTiming.durMs >= 3000);
    assert(squirtTiming.hitMs > squirtTiming.releaseMs);
    assert(squirtTiming.hitMs - squirtTiming.releaseMs == 200);

    // Sound (track 3)
    const auto soundTiming = tt::world::getMovieTiming(3, 0);
    assert(soundTiming.releaseMs <= soundTiming.hitMs);
    assert(soundTiming.hitMs <= soundTiming.durMs);

    // Drop (track 6)
    const auto dropTiming = tt::world::getMovieTiming(6, 0);
    assert(dropTiming.releaseMs <= dropTiming.hitMs);
    assert(dropTiming.hitMs <= dropTiming.durMs);

    // Heal (track 0)
    const auto healTiming = tt::world::getMovieTiming(0, 0);
    assert(healTiming.releaseMs <= healTiming.hitMs);
    assert(healTiming.hitMs <= healTiming.durMs);

    // Cog attack (-1)
    const auto cogTiming = tt::world::getMovieTiming(-1, 0);
    assert(cogTiming.releaseMs == 1000);
    assert(cogTiming.hitMs == 1200);
    assert(cogTiming.durMs == 2200);

    printf("  Movie timing tests passed.\n");
}

void testSplatConfigs() {
    printf("Testing splat color and scale configurations...\n");

    // Tart (purple tint, scale 0.3)
    const auto tartCfg = tt::world::getSplatConfig(4, 0);
    assert(approx(tartCfg.r, 0.215686f));
    assert(approx(tartCfg.g, 0.156863f));
    assert(approx(tartCfg.b, 0.580392f));
    assert(approx(tartCfg.a, 1.0f));
    assert(approx(tartCfg.scale, 0.3f));

    // Fruit pie slice (purple tint, scale 0.5)
    const auto fruitCfg = tt::world::getSplatConfig(4, 1);
    assert(approx(fruitCfg.r, 0.215686f));
    assert(approx(fruitCfg.g, 0.156863f));
    assert(approx(fruitCfg.b, 0.580392f));
    assert(approx(fruitCfg.scale, 0.5f));

    // Cream pie slice (yellow tint, scale 0.5)
    const auto creamCfg = tt::world::getSplatConfig(4, 2);
    assert(approx(creamCfg.r, 0.980392f));
    assert(approx(creamCfg.g, 0.945098f));
    assert(approx(creamCfg.b, 0.094118f));
    assert(approx(creamCfg.scale, 0.5f));

    // Splash (light blue, scale 1.0)
    const auto splashCfg = tt::world::getSplatConfig(5, 0);
    assert(approx(splashCfg.r, 0.75f));
    assert(approx(splashCfg.g, 0.75f));
    assert(approx(splashCfg.b, 1.0f));
    assert(approx(splashCfg.scale, 1.0f));

    printf("  Splat configuration tests passed.\n");
}

void testGagAtlasSubtextures() {
    printf("Testing gag atlas subtexture tables...\n");

    for (int t = 0; t < 7; ++t) {
        for (int l = 0; l < 7; ++l) {
            const auto& st = tt::world::kGagSubTextures[t][l];
            assert(st.width == 28);
            assert(st.height == 28);

            // Valid UV range [0, 1]
            assert(st.left >= 0.0f && st.left <= 1.0f);
            assert(st.right >= 0.0f && st.right <= 1.0f);
            assert(st.bottom >= 0.0f && st.bottom <= 1.0f);
            assert(st.top >= 0.0f && st.top <= 1.0f);

            // Left < Right
            assert(st.left < st.right);
            // Top > Bottom in tex3ds unrotated subtexture
            assert(st.top > st.bottom);

            // Dimensions correspond to roughly 28/256
            const float du = st.right - st.left;
            const float dv = st.top - st.bottom;
            assert(approx(du, 28.0f / 256.0f, 0.01f));
            assert(approx(dv, 28.0f / 256.0f, 0.01f));
        }
    }

    printf("  Gag atlas subtexture tests passed (all 49 gags valid).\n");
}

} // namespace

int main(int argc, char** argv) {
    printf("=== Battle Fx Host Test ===\n");
    testBattleHands();
    testHandSampling();
    testHandRates();
    testHandExtents();
    for (int i = 1; i < argc; ++i) testBakedHands(argv[i]);
    if (argc > 1) printf("  Verified all frames of %d baked hand tracks.\n", argc - 1);
    testProjectileArc();
    testProjectileSounds();
    testMovieTimings();
    testSplatConfigs();
    testGagAtlasSubtextures();
    printf("All battle fx host tests passed!\n");
    return 0;
}
