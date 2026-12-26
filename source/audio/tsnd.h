#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace tt::audio {

// ---- .tsnd format (mirror of tools/pipeline/audio_tsnd.py, keep in sync) ----
constexpr char kTsndMagic[4] = {'T', 'S', 'N', 'D'};
constexpr uint16_t kTsndVersion = 1;
constexpr uint8_t kEncPcm16 = 1;
constexpr uint8_t kEncAdpcm = 2;
constexpr uint32_t kFlagLoop = 1;
constexpr uint32_t kBlockHeaderBytes = 32;
constexpr uint32_t kAdpcmSamplesPerFrame = 14;
constexpr uint32_t kAdpcmBytesPerFrame = 8;

struct TsndHeader {
    char magic[4];
    uint16_t version;
    uint8_t encoding;
    uint8_t channels;
    uint32_t sampleRate;
    uint32_t numSamples;
    uint32_t loopStart;
    uint32_t loopEnd;
    uint32_t flags;
    uint32_t blockSamples;
    uint32_t blockBytes;
    uint32_t blockStride;
    uint32_t numBlocks;
    uint32_t numFrames;
    uint32_t dataOffset;
    uint32_t dataSize;
    uint8_t reserved[8];
};
static_assert(sizeof(TsndHeader) == 64, "TSND header layout");

struct AdpcmCtx {
    uint16_t ps;
    int16_t hist0;
    int16_t hist1;
    uint16_t pad;
};
static_assert(sizeof(AdpcmCtx) == 8, "TSND ctx layout");

struct TsndChannel {
    int16_t coefs[16];
    AdpcmCtx loopCtx;
    uint8_t reserved[8];
};
static_assert(sizeof(TsndChannel) == 48, "TSND channel layout");

// A baked mono effect has one channel, padding to a 32-byte boundary,
// then one block header. Read it in one pass, leaving the file positioned
// for a direct read into the existing linear sample buffer.
struct SfxPrefix {
    TsndHeader header;
    TsndChannel channel;
    uint8_t padding[16];
    AdpcmCtx ctx;
    uint8_t reserved[kBlockHeaderBytes - sizeof(AdpcmCtx)];
};
static_assert(offsetof(SfxPrefix, ctx) == 128 && sizeof(SfxPrefix) == 160);

inline bool readSfxPrefix(FILE* file, SfxPrefix& prefix) {
    if (!file) return false;
    const size_t bytes = fread(&prefix, 1, sizeof(prefix), file);
    if (bytes < sizeof(TsndHeader) + sizeof(TsndChannel)) return false;
    const uint32_t offset = prefix.header.dataOffset;
    if (offset == offsetof(SfxPrefix, ctx)) return bytes == sizeof(prefix);
    // Keep support for files with a different amount of alignment padding.
    if (offset < sizeof(TsndHeader) + sizeof(TsndChannel) || offset > INT32_MAX - kBlockHeaderBytes)
        return false;
    return fseek(file, long(offset), SEEK_SET) == 0 &&
           fread(&prefix.ctx, sizeof(prefix.ctx), 1, file) == 1 &&
           fseek(file, long(offset + kBlockHeaderBytes), SEEK_SET) == 0;
}

} // namespace tt::audio
