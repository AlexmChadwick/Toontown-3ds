// Both battle caches share one audio preview. A hint may only queue bytes.
#include "audio/sfx_stage.h"
#include "world/battle_cue.h"
#include <cassert>

namespace {
tt::audio::SfxStage stage;
struct Slot {
    char name[32]{};
    tt::audio::SfxId id = tt::audio::kInvalidSfx;
    tt::audio::VoiceHandle voice = tt::audio::kNoVoice;
};
}

// Use the real one-slot queue. No playback, eviction or load stub is linked.
void tt::audio::prepareSfx(const char* path) { stage.queue(path); }

template<int N>
static void check(const char* cue, const char* path) {
    using tt::world::prepareBattleCue;
    Slot cache[N];
    prepareBattleCue(cache, cue);
    assert(!strcmp(stage.path, path) && !stage.release());

    for (int i = 0; i < N; ++i) {
        snprintf(cache[i].name, sizeof(cache[i].name), "resident_%d", i);
        cache[i].id = i;
        cache[i].voice = i + 1;
    }
    unsigned char before[sizeof(cache)];
    memcpy(before, cache, sizeof(cache));
    for (const auto& slot : cache) prepareBattleCue(cache, slot.name);
    assert(!stage.path[0]);

    // An earlier cue keeps its position through open, partial read and ready.
    stage.queue("earlier.tsnd");
    prepareBattleCue(cache, cue);
    assert(!strcmp(stage.path, "earlier.tsnd"));
    uint8_t samples[2] = {7, 9};
    stage.data = samples;
    stage.prefix.header.blockBytes = sizeof(samples);
    for (unsigned n = 1; n <= sizeof(samples); ++n) {
        stage.offset = n;
        prepareBattleCue(cache, cue);
        assert(!strcmp(stage.path, "earlier.tsnd") && stage.data == samples && stage.offset == n);
    }
    assert(stage.ready() && stage.release() == samples);

    // The next cold effect still stages with every slot occupied and voiced.
    prepareBattleCue(cache, cue);
    assert(!strcmp(stage.path, path) && !memcmp(before, cache, sizeof(cache)));
    assert(!stage.release());
    cache[0].id = tt::audio::kInvalidSfx;
    prepareBattleCue(cache, cache[0].name); // stale name in a free slot
    assert(stage.path[0] && !stage.release());
}

int main() {
    check<6>("toon_hit", "sdmc:/3ds/toontown3ds/data/audio/toon_hit.tsnd");
    check<8>("SA_hangup", "sdmc:/3ds/toontown3ds/data/audio/SA_hangup.tsnd");
}
