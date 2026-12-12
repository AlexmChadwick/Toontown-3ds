#include "render/stereo_replay.h"

namespace tt::render {

namespace {

// PICA register ids (libctru gpu/registers.h), spelled out so the host test needs no libctru.
constexpr uint32_t kRegFinalize = 0x0010;
constexpr uint32_t kRegRenderbufDim = 0x006E;
constexpr uint32_t kRegDepthFormat = 0x0116;
constexpr uint32_t kRegColorFormat = 0x0117;
constexpr uint32_t kRegDepthLoc = 0x011C;
constexpr uint32_t kRegFramebufferDim = 0x011E;
constexpr uint32_t kRegCmdBufFirst = 0x0238; // CMDBUF_SIZE0 .. CMDBUF_JUMP1
constexpr uint32_t kRegCmdBufLast = 0x023D;
constexpr uint32_t kRegUniformConfig = 0x02C0;
constexpr uint32_t kRegUniformDataFirst = 0x02C1;
constexpr uint32_t kRegUniformDataLast = 0x02C8;

// Any register of reg..reg+n-1 that names this eye's framebuffer or the command list.
bool eyeSpecific(uint32_t reg, uint32_t n) {
    const auto hits = [&](uint32_t lo, uint32_t hi) { return reg <= hi && reg + n - 1 >= lo; };
    return hits(kRegFinalize, kRegFinalize) || hits(kRegRenderbufDim, kRegRenderbufDim) ||
           hits(kRegDepthFormat, kRegColorFormat) || hits(kRegDepthLoc, kRegFramebufferDim) ||
           hits(kRegCmdBufFirst, kRegCmdBufLast);
}

struct UniformCursor {
    int reg = -1;        // vec4 register the next data word lands in
    uint32_t lane = 0;   // word within it
    uint32_t perVec = 4; // 32-bit floats: 4 words a register; f24 (shader constants): 3
};

// `n` data words starting at p[0], p[stride], ...: rewrite those that land on the projection
// rows, then advance the cursor past them.
bool uniformData(UniformCursor& u, uint32_t* p, uint32_t stride, uint32_t n, const uint32_t* projection) {
    if (u.reg < 0) return false;
    const int first = u.reg - static_cast<int>(kReplayProjectionReg);
    if (first < 4) {
        // Words j land on register first + (lane + j) / perVec.
        const int64_t lo = first >= 0 ? 0 : int64_t(-first) * u.perVec - u.lane;
        const int64_t hi = int64_t(4 - first) * u.perVec - u.lane; // exclusive
        const uint32_t begin = lo < 0 ? 0 : uint32_t(lo);
        const uint32_t end = hi > int64_t(n) ? n : uint32_t(hi);
        if (begin < end && u.perVec != 4) return false; // an f24 projection row: cannot rewrite it
        for (uint32_t j = begin; j < end; ++j) {
            const uint32_t w = u.lane + j;
            p[j * stride] = projection[(first + int(w / 4)) * 4 + w % 4];
        }
    }
    const uint32_t words = u.lane + n;
    u.reg += static_cast<int>(words / u.perVec);
    u.lane = words % u.perVec;
    return true;
}

} // namespace

bool patchStereoReplay(uint32_t* words, uint32_t count, const uint32_t projection[16], uint32_t* refusedReg) {
    uint32_t sink = 0;
    uint32_t& refused = refusedReg ? *refusedReg : sink;
    UniformCursor u;
    uint32_t i = 0;
    while (i < count) {
        refused = 0xFFFF;
        if (count - i < 2) return false;
        const uint32_t header = words[i + 1];
        const uint32_t reg = header & 0xFFFF;
        const uint32_t mask = (header >> 16) & 0xF;
        const uint32_t extra = (header >> 20) & 0xFF;
        const bool incremental = (header >> 31) != 0;
        if ((header >> 28) & 0x7) return false; // reserved bits: not a header we wrote
        const uint32_t total = 2 + extra + (extra & 1);
        if (total > count - i) return false;
        const uint32_t n = extra + 1;
        // Parameter k is words[i] for k = 0, else words[i + 1 + k].
        refused = reg;
        if (eyeSpecific(reg, incremental ? n : 1)) return false;
        const uint32_t last = incremental ? reg + n - 1 : reg;
        if (reg <= kRegUniformDataLast && last >= kRegUniformConfig) {
            if (mask != 0xF) return false;
            if (incremental && reg < kRegUniformConfig) return false; // runs into the window
            uint32_t k = 0;
            if (reg == kRegUniformConfig) {
                const uint32_t config = words[i];
                u.reg = static_cast<int>(config & 0x7F);
                u.perVec = (config >> 31) ? 4 : 3;
                u.lane = 0;
                if (!incremental) {
                    // Every parameter rewrites the index; only the last one counts.
                    if (n > 1) {
                        const uint32_t c = words[i + n];
                        u.reg = static_cast<int>(c & 0x7F);
                        u.perVec = (c >> 31) ? 4 : 3;
                    }
                    i += total;
                    continue;
                }
                k = 1;
            }
            // Data parameters k..: incremental ones stop at 0x2C8 (the window ends there).
            uint32_t dataEnd = n;
            if (incremental && reg + n - 1 > kRegUniformDataLast) dataEnd = kRegUniformDataLast - reg + 1;
            if (incremental && dataEnd < n) return false; // runs past the uniform window
            if (k < dataEnd) {
                if (k == 0) {
                    // words[i], then words[i + 2 ..]: patch them as two runs.
                    if (!uniformData(u, words + i, 1, 1, projection)) return false;
                    k = 1;
                }
                if (k < dataEnd && !uniformData(u, words + i + 1 + k, 1, dataEnd - k, projection)) return false;
            }
        }
        i += total;
    }
    refused = 0;
    return true;
}

} // namespace tt::render
