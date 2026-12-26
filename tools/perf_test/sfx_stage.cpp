#include "audio/audio.h"
#include "audio/sfx_stage.h"

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <unistd.h>

using namespace tt::audio;

namespace {
uint8_t* allocate(const TsndHeader& h) {
    return static_cast<uint8_t*>(malloc(h.blockBytes));
}

int compared = 0;

void compare(const char* path, bool finishEarly) {
    FILE* file = fopen(path, "rb");
    assert(file);
    SfxPrefix expected;
    assert(readSfxPrefix(file, expected));
    const auto& h = expected.header;
    if (h.channels != 1 || h.numBlocks != 1) {
        fclose(file);
        return;
    }
    if (!finishEarly) ++compared;
    std::vector<uint8_t> payload(h.blockBytes);
    assert(fread(payload.data(), 1, payload.size(), file) == payload.size());
    fclose(file);

    SfxStage stage;
    stage.queue(path);
    assert(stage.advance(allocate) && stage.file && !stage.data);
    stage.queue("unrelated.tsnd");
    assert(!strcmp(stage.path, path));
    assert(stage.advance(allocate) && stage.data && !stage.ready());
    assert(!memcmp(&stage.prefix, &expected, sizeof(expected)));
    int ticks = 2;
    while (!stage.ready()) {
        uint32_t before = stage.offset;
        if (finishEarly && before) assert(stage.readChunk(UINT32_MAX));
        else {
            assert(stage.advance(allocate));
            assert(stage.offset > before && stage.offset - before <= SfxStage::kChunk);
        }
        ++ticks;
    }
    assert(!stage.file && stage.advance(allocate));
    auto* data = stage.release();
    assert(!memcmp(data, payload.data(), payload.size()));
    free(data);
    assert(!stage.path[0] && !stage.file && !stage.data && !stage.ready() && !stage.release());
    if (!finishEarly && (strstr(path, "whistle") || strstr(path, "Cog_Death") ||
        strstr(path, "cogfall_apart") || strstr(path, "hangup") || strstr(path, "rubber_stamp")))
        printf("%s: %d ticks\n", path, ticks);
}

void failures(const char* tmp) {
    SfxStage stage;
    SfxPrefix h{};
    h.header.dataOffset = offsetof(SfxPrefix, ctx);
    h.header.blockBytes = 4096;
    FILE* file = fopen(tmp, "wb");
    assert(file && fwrite(&h, 1, sizeof(h), file) == sizeof(h));
    fclose(file);
    stage.queue(tmp);
    assert(stage.advance(allocate));
    assert(!stage.advance([](const TsndHeader&) -> uint8_t* { return nullptr; }));
    assert(!stage.release() && !stage.file);
    for (int cancel = 0; cancel <= 3; ++cancel) {
        stage.queue(tmp);
        if (cancel >= 1) assert(stage.advance(allocate));
        if (cancel >= 2) assert(stage.advance(allocate));
        if (cancel >= 3) assert(!stage.advance(allocate)); // truncated payload
        assert(!stage.ready());
        free(stage.release());
        assert(!stage.file && !stage.data && !stage.path[0]);
    }
    assert(remove(tmp) == 0);
    stage.queue(tmp);
    assert(!stage.advance(allocate));
    assert(!stage.release());
    char longName[128];
    memset(longName, 'x', sizeof(longName));
    longName[sizeof(longName) - 1] = 0;
    stage.queue(longName);
    assert(!stage.path[0]);
}
} // namespace

int main(int argc, char** argv) {
    static_assert(!fitsSfx(kMusicRingBytes, SIZE_MAX));
    static_assert(!fitsSfx(kAudioBudget, 1));
    static_assert(!fitsSfx(0, 0));
    for (size_t used = kMusicRingBytes; used < kAudioBudget; used += 128) {
        assert(fitsSfx(used, kAudioBudget - used));
        assert(!fitsSfx(used, kAudioBudget - used + 1));
    }
    char tmp[] = "/tmp/sfx-test.XXXXXX";
    const int fd = mkstemp(tmp);
    assert(fd >= 0);
    close(fd);
    failures(tmp);
    for (int i = 1; i < argc; ++i) {
        compare(argv[i], false);
        compare(argv[i], true);
    }
    assert(argc == 1 || compared > 0);
    printf("Checked cancellation, failure, early playback and staged reads in %d effects\n", compared);
}
