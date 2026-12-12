// Host check of render/stereo_replay: commands laid out exactly as libctru's GPUCMD_Add
// writes them (first parameter, header, remaining parameters, pad to an even word count).
#include "render/stereo_replay.h"

#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

using Words = std::vector<uint32_t>;

uint32_t header(bool incremental, uint32_t mask, uint32_t reg, uint32_t params) {
    return (incremental ? 1u << 31 : 0u) | (params - 1) << 20 | (mask & 0xF) << 16 | (reg & 0x3FF);
}

// GPUCMD_Add, including its split into commands of at most 256 parameters.
void add(Words& w, uint32_t reg, const uint32_t* p, uint32_t n, bool incremental = false, uint32_t mask = 0xF) {
    while (n) {
        const uint32_t take = n > 256 ? 256 : n;
        w.push_back(p[0]);
        w.push_back(header(incremental, mask, reg, take));
        for (uint32_t k = 1; k < take; ++k) w.push_back(p[k]);
        if ((take - 1) & 1) w.push_back(0);
        if (incremental) reg += take;
        p += take;
        n -= take;
    }
}

void write(Words& w, uint32_t reg, uint32_t v) { add(w, reg, &v, 1); }

// C3D_UpdateUniforms: index, then the vec4 words of registers first..first+count-1.
void uniforms(Words& w, uint32_t first, const uint32_t* data, uint32_t count) {
    write(w, 0x2C0, 0x80000000u | first);
    add(w, 0x2C1, data, count * 4);
}

uint32_t leftWord(int i) { return 0x1000 + i; }
uint32_t rightWord(int i) { return 0x2000 + i; }

} // namespace

int main() {
    uint32_t left[16], right[16], model[16], tint[4];
    for (int i = 0; i < 16; ++i) {
        left[i] = leftWord(i);
        right[i] = rightWord(i);
        model[i] = 0x3000 + i;
    }
    for (int i = 0; i < 4; ++i) tint[i] = 0x4000 + i;

    // A left-eye pass: draw state, a projection + modelView + tint upload in one range (bindMode
    // then a draw), a draw, a modelView-only upload, and a projection rebind on its own.
    Words w;
    write(w, 0x229, 0x100);              // GEOSTAGE_CONFIG, masked style write
    add(w, 0x112, tint, 4, true);        // COLORBUFFER_READING.. (depth state change, not an address)
    uint32_t merged[36];
    memcpy(merged, left, sizeof left);
    memcpy(merged + 16, model, sizeof model);
    memcpy(merged + 32, tint, sizeof tint);
    uniforms(w, 0, merged, 9);
    write(w, 0x22E, 1); // DRAWELEMENTS
    uniforms(w, 4, model, 4);
    write(w, 0x22E, 1);
    uniforms(w, 0, left, 4);
    const Words original = w;

    assert(tt::render::patchStereoReplay(w.data(), uint32_t(w.size()), right));
    // Every projection word is the right eye's, nothing else changed.
    size_t projections = 0;
    for (size_t i = 0; i < w.size(); ++i) {
        if (original[i] >= 0x1000 && original[i] < 0x1010) {
            assert(w[i] == rightWord(int(original[i] - 0x1000)));
            ++projections;
        } else {
            assert(w[i] == original[i]);
        }
    }
    assert(projections == 32);
    // Running it again is idempotent and the left matrix comes back with the left words.
    assert(tt::render::patchStereoReplay(w.data(), uint32_t(w.size()), left));
    assert(w == original);

    // Projection rows split over two uploads (c2..c3, then c3..c4): only c0..c3 change.
    {
        uint32_t c3c4[8];
        memcpy(c3c4, left + 12, 16);
        memcpy(c3c4 + 4, model, 16);
        Words s;
        uniforms(s, 2, left + 8, 2);
        uniforms(s, 3, c3c4, 2);
        assert(tt::render::patchStereoReplay(s.data(), uint32_t(s.size()), right));
        Words want;
        uniforms(want, 2, right + 8, 2);
        memcpy(c3c4, right + 12, 16);
        uniforms(want, 3, c3c4, 2);
        assert(s == want);
    }
    // Long uploads are split by GPUCMD_Add at 256 parameters; the index runs on.
    {
        Words s;
        uint32_t big[96 * 4];
        for (int i = 0; i < 96 * 4; ++i) big[i] = 0x5000 + i;
        memcpy(big, left, sizeof left);
        uniforms(s, 0, big, 96);
        assert(tt::render::patchStereoReplay(s.data(), uint32_t(s.size()), right));
        Words want;
        memcpy(big, right, sizeof right);
        uniforms(want, 0, big, 96);
        assert(s == want);
        // A projection that only falls in the second command: upload c60..c95 then c0..c3 split.
        Words t;
        uint32_t two[68 * 4];
        for (int i = 0; i < 68 * 4; ++i) two[i] = 0x6000 + i;
        uniforms(t, 60, two, 68); // wraps past c95 in the counter: never projection
        const Words before = t;
        assert(tt::render::patchStereoReplay(t.data(), uint32_t(t.size()), right));
        assert(t == before);
    }
    // citro3d's shader constants: one incremental write of the f24 index then 3 data words a
    // register (C3D_UpdateUniforms after a program bind). Kept as is; the next f32 upload into
    // c0 after them is still patched, so the 3-word lanes must not shift it.
    {
        Words s;
        uint32_t c20[4] = {0x00000014u, 0x7001, 0x7002, 0x7003};
        uint32_t c21[4] = {0x00000015u, 0x7011, 0x7012, 0x7013};
        add(s, 0x2C0, c20, 4, true);
        add(s, 0x2C0, c21, 4, true);
        write(s, 0x2C0, 0x00000016u); // f24 run of two registers through 0x2C1
        uint32_t six[6] = {0x7021, 0x7022, 0x7023, 0x7031, 0x7032, 0x7033};
        add(s, 0x2C1, six, 6);
        uniforms(s, 0, left, 4);
        assert(tt::render::patchStereoReplay(s.data(), uint32_t(s.size()), right));
        Words want;
        add(want, 0x2C0, c20, 4, true);
        add(want, 0x2C0, c21, 4, true);
        write(want, 0x2C0, 0x00000016u);
        add(want, 0x2C1, six, 6);
        uniforms(want, 0, right, 4);
        assert(s == want);
        // f24 data at the top registers is left alone.
        Words t;
        write(t, 0x2C0, 0x0000005Eu); // c94, c95, then the counter is past c95
        add(t, 0x2C1, six, 6);
        assert(tt::render::patchStereoReplay(t.data(), uint32_t(t.size()), right));
    }
    // Incremental data writes over 0x2C1..0x2C8 count as uniform data too.
    {
        Words s;
        write(s, 0x2C0, 0x80000000u);
        add(s, 0x2C1, left, 8, true);
        assert(tt::render::patchStereoReplay(s.data(), uint32_t(s.size()), right));
        Words want;
        write(want, 0x2C0, 0x80000000u);
        add(want, 0x2C1, right, 8, true);
        assert(s == want);
    }

    // Spans that must not be replayed for the other eye.
    auto refuses = [&](const Words& s) {
        Words copy = s;
        return !tt::render::patchStereoReplay(copy.data(), uint32_t(copy.size()), right);
    };
    {
        Words s = original;
        write(s, 0x11D, 0x18000000); // COLORBUFFER_LOC: a framebuffer bind inside the span
        assert(refuses(s));
        Words d = original;
        write(d, 0x11C, 0x18000000);
        assert(refuses(d));
        Words f = original;
        write(f, 0x10, 0x12345678); // FINALIZE (a split)
        assert(refuses(f));
        Words j = original;
        write(j, 0x23D, 1); // CMDBUF_JUMP1
        assert(refuses(j));
        Words r = original;
        write(r, 0x6E, 0x01000000); // RENDERBUF_DIM
        assert(refuses(r));
        Words inc; // an incremental write that runs into FRAMEBUFFER_DIM
        add(inc, 0x11B, tint, 4, true);
        assert(refuses(inc));
        Words f24; // f24 uniform mode over c0
        write(f24, 0x2C0, 0x00000000u);
        add(f24, 0x2C1, left, 3);
        assert(refuses(f24));
        Words f24b; // f24 at c1, after a full f32 c0 in the same span
        uniforms(f24b, 0, left, 1);
        uint32_t cfg[4] = {0x00000001u, 1, 2, 3};
        add(f24b, 0x2C0, cfg, 4, true);
        assert(refuses(f24b));
        Words orphan; // data before any index write
        add(orphan, 0x2C1, left, 4);
        assert(refuses(orphan));
        Words masked; // a masked index write
        add(masked, 0x2C0, left, 1, false, 0x3);
        assert(refuses(masked));
        Words into; // an incremental write from below the uniform window into it
        add(into, 0x2BE, tint, 4, true);
        assert(refuses(into));
        Words past; // an incremental uniform write past 0x2C8
        uint32_t ten[10] = {0x80000000u};
        add(past, 0x2C0, ten, 10, true);
        assert(refuses(past));
        Words cut = original; // truncated in the middle of a command
        cut.pop_back();
        assert(refuses(cut));
        Words odd = original;
        odd.push_back(0);
        assert(refuses(odd));
    }
    // Empty span: nothing to patch.
    assert(tt::render::patchStereoReplay(nullptr, 0, right));
    puts("stereo_replay: ok");
    return 0;
}
