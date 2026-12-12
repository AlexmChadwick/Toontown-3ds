// Compare the batched load against the original individual field reads.
#include "audio/tsnd.h"

#include <cassert>
#include <cstring>
#include <vector>

using namespace tt::audio;

namespace {

void compare(FILE* file) {
    rewind(file);
    TsndHeader h;
    TsndChannel channel;
    AdpcmCtx ctx;
    assert(fread(&h, sizeof(h), 1, file) == 1);
    assert(fread(&channel, sizeof(channel), 1, file) == 1);
    assert(fseek(file, h.dataOffset, SEEK_SET) == 0 && fread(&ctx, sizeof(ctx), 1, file) == 1);
    assert(fseek(file, h.dataOffset + kBlockHeaderBytes, SEEK_SET) == 0);
    std::vector<unsigned char> old(h.blockBytes), payload(h.blockBytes);
    assert(fread(old.data(), old.size(), 1, file) == 1);

    rewind(file);
    SfxPrefix prefix;
    assert(readSfxPrefix(file, prefix));
    assert(!memcmp(&prefix.header, &h, sizeof(h)));
    assert(!memcmp(&prefix.channel, &channel, sizeof(channel)));
    assert(!memcmp(&prefix.ctx, &ctx, sizeof(ctx)));
    assert(ftell(file) == long(h.dataOffset + kBlockHeaderBytes));
    assert(fread(payload.data(), payload.size(), 1, file) == 1 && payload == old);
}

void fixture(uint32_t offset, size_t bytes, bool valid) {
    SfxPrefix prefix{};
    prefix.header.dataOffset = offset;
    prefix.header.blockBytes = 8;
    unsigned char blob[256];
    for (size_t i = 0; i < sizeof(blob); ++i) blob[i] = static_cast<unsigned char>(i);
    memcpy(blob, &prefix.header, sizeof(prefix.header));
    FILE* file = tmpfile();
    assert(file && fwrite(blob, 1, bytes, file) == bytes);
    rewind(file);
    assert(readSfxPrefix(file, prefix) == valid);
    if (valid) compare(file);
    fclose(file);
}

} // namespace

int main(int argc, char** argv) {
    fixture(112, 152, true);
    fixture(128, 168, true);
    fixture(192, 232, true);
    fixture(96, 168, false);
    fixture(UINT32_MAX, 168, false);
    fixture(192, 198, false);
    for (size_t size = 0; size < 160; ++size) fixture(128, size, false);

    int mono = 0, canonical = 0;
    for (int i = 1; i < argc; ++i) {
        FILE* file = fopen(argv[i], "rb");
        assert(file);
        TsndHeader h;
        assert(fread(&h, sizeof(h), 1, file) == 1 && !memcmp(h.magic, kTsndMagic, 4));
        if (h.channels == 1 && h.numBlocks == 1) {
            ++mono;
            if (h.dataOffset == offsetof(SfxPrefix, ctx)) ++canonical;
            compare(file);
        }
        fclose(file);
    }
    assert(argc == 1 || mono > 0);
    std::printf("Matched %d installed mono effects, %d sequential prefixes\n", mono, canonical);
}
