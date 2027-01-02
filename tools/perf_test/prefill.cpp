#include "audio/prefill.h"
#include "audio/battle_opening.h"

#include <cassert>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

// Compare the staged lead and the remaining stream with a regular read,
// including the first refill at the inherited descriptor position.
static void checkTrack(const char* path) {
    using namespace tt::audio;
    int fd = open(path, O_RDONLY);
    assert(fd >= 0);
    unsigned char prefix[kMusicPrefix];
    size_t n = 0;
    while (n < sizeof(prefix)) {
        auto got = read(fd, prefix + n, sizeof(prefix) - n);
        assert(got > 0);
        n += size_t(got);
    }
    FILE* view = fmemopen(prefix, n, "rb");
    FILE* staged = fdopen(fd, "rb");
    FILE* regular = fopen(path, "rb");
    assert(view && staged && regular);
    setvbuf(staged, nullptr, _IONBF, 0);
    TsndHeader h;
    assert(fread(&h, sizeof(h), 1, view) == 1 && !memcmp(h.magic, kTsndMagic, 4));
    assert(!fclose(view) && h.blockStride);
    const auto start = musicStartup(h, true, 7, 128 * 1024);
    assert(matchesPrefix(h, start, n) && !matchesPrefix(h, start, n - 1));
    BattleOpening opening;
    FILE* shortFile = fmemopen(prefix, n - 1, "rb");
    assert(shortFile && !opening.read(shortFile) && !fclose(shortFile));
    assert(!opening.position(regular, kBattleTrack, h, start));
    assert(opening.read(regular));
    for (int replay = 0; replay < 3; ++replay) {
        rewind(regular);
        assert(!opening.position(regular, "street", h, start));
        auto changed = h;
        ++changed.sampleRate;
        assert(!opening.position(regular, kBattleTrack, changed, start));
        assert(!opening.position(regular, kBattleTrack, h, {0, 0}));
        assert(ftell(regular) == 0);
        const auto* data = opening.position(regular, kBattleTrack, h, start);
        assert(data && !memcmp(data, prefix + h.dataOffset, start.bytes));
        assert(ftell(regular) == long(n));
    }
    assert(fgetc(regular) == fgetc(staged));
    assert(!fseek(staged, long(n), SEEK_SET));
    unsigned char a[kMusicPrefix], b[kMusicPrefix];
    assert(fseek(regular, long(h.dataOffset), SEEK_SET) == 0);
    assert(fread(a, 1, start.bytes, regular) == start.bytes && !memcmp(a, prefix + h.dataOffset, start.bytes));
    for (;;) {
        const size_t count = fread(a, 1, sizeof(a), regular);
        assert(fread(b, 1, sizeof(b), staged) == count && !memcmp(a, b, count));
        if (count < sizeof(a)) break;
    }
    assert(feof(regular) && feof(staged) && !ferror(regular) && !ferror(staged));
    assert(!fclose(regular) && !fclose(staged));
}

int main(int argc, char** argv) {
    using tt::audio::prefillBytes;
    constexpr size_t ring = 128 * 1024;
    constexpr size_t stride = 16416;
    for (size_t slots = 3; slots <= 8; ++slots) {
        for (uint32_t end = 1; end <= 9 * 14336; ++end) {
            const size_t bytes = prefillBytes(end, 14336, 9, stride, slots, ring);
            const bool contiguous = (end + 14335) / 14336 >= slots;
            assert(bytes == (contiguous && slots * stride <= ring ? slots * stride : 0));
        }
    }
    assert(!prefillBytes(1000, 0, 1, 1, 1, ring));
    assert(!prefillBytes(1000, 1, 6, 1, 7, ring));
    assert(!prefillBytes(UINT32_MAX, 1, 8, SIZE_MAX, 8, ring));
    assert(prefillBytes(200000, 14336, 14, stride, 7, ring) == stride * 7);
    using tt::audio::startupSlots;
    assert(startupSlots(7, 14336, 32000, 7 * stride) == 3);
    assert(startupSlots(7, 14336, 32000, 0) == 7);
    assert(startupSlots(7, 14336, 48000, 7 * stride) == 7);
    assert(startupSlots(3, 14336, 32000, 3 * stride) == 3);
    for (int slots = 3; slots <= 8; ++slots) {
        const int initial = startupSlots(slots, 14336, 32000, slots * stride);
        int next = 0;
        for (int s = 0; s < initial; ++s) next = (s + 1) % slots;
        for (int s = initial; s < slots; ++s) {
            assert(next == s);
            next = (next + 1) % slots;
        }
        assert(next == 0);
    }
    std::puts("Contiguous music prefill and short loop fallback checked");
    using namespace tt::audio;
    TsndHeader h{};
    h.blockSamples = 14336;
    h.sampleRate = 32000;
    h.numBlocks = 9;
    h.loopEnd = h.numSamples = h.numBlocks * h.blockSamples;
    h.blockStride = stride;
    h.channels = 2;
    h.dataOffset = 160;
    auto lead = musicStartup(h, true, 7, ring);
    assert(lead.slots == 3 && lead.bytes == 3 * stride && matchesPrefix(h, lead, kMusicPrefix));
    assert(!matchesPrefix(h, lead, kMusicPrefix + 1));
    h.loopEnd = 2048;
    assert(!matchesPrefix(h, musicStartup(h, true, 7, ring), kMusicPrefix));
    assert(matchesPrefix(h, musicStartup(h, false, 7, ring), kMusicPrefix));
    h.dataOffset = 0;
    assert(!matchesPrefix(h, lead, lead.bytes));
    h.dataOffset = UINT32_MAX;
    assert(!matchesPrefix(h, lead, kMusicPrefix));
    for (int i = 1; i < argc; ++i) checkTrack(argv[i]);
    printf("Compared %d complete music streams\n", argc - 1);
}
