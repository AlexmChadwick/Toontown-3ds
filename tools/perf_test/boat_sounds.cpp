// Ferry timing, ownership and cleanup without an audio device.
#include "world/boat_sounds.h"
#include <cassert>
#include <cstring>

namespace {
const char* owner;
bool ready, enabled;
int loads, frees, cancellations;
}
namespace tt::audio {
bool available() { return enabled; }
bool canPrepareSfx() { return enabled && !owner; }
void prepareSfx(const char* path) {
    assert(!owner);
    owner = path;
    ready = false;
}
bool preparedSfx(const char* path, bool* done) {
    const bool match = owner && !std::strcmp(owner, path);
    if (done) *done = ready && match;
    return match;
}
SfxId loadSfx(const char* path) {
    if (preparedSfx(path)) {
        assert(ready);
        owner = nullptr;
    }
    return ++loads;
}
void freeSfx(SfxId id) {
    assert(id > 0 && id <= loads);
    ++frees;
}
void cancelPreparedSfx() {
    assert(owner);
    owner = nullptr;
    ++cancellations;
}
} // namespace tt::audio

int main() {
    using Sounds = tt::world::BoatSounds;
    Sounds s;
    assert(s.update() == -1 && !owner);
    enabled = true;
    uint8_t fired = 0;
    for (int i = 0; i < Sounds::Count; ++i) {
        assert(s.update() == -1 && owner == Sounds::paths[i]);
        for (int n = 0; n < 12; ++n) assert(s.update() == -1);
        assert(!s.due(i, 0, 1 << i, fired));
        ready = true;
        assert(s.update() == i && !owner);
        assert(!s.due(i, -0.1f, 1 << i, fired));
        assert(s.due(i, 0.74f, 1 << i, fired));
        assert(!s.due(i, 0.74f, 1 << i, fired));
    }
    assert(fired == 15 && loads == 4 && s.update() == -1);
    s.release();
    assert(frees == 4 && !cancellations);
    fired = 0;
    assert(!s.due(Sounds::Bell, 0.75f, 1, fired) && fired == 1);
    assert(s.update() == -1 && owner);
    s.release();
    assert(!owner && cancellations == 1);
    assert(s.update() == -1);
    owner = "other.tsnd";
    s.release();
    assert(owner && cancellations == 1);
    for (int i = 1; i < 30; ++i) assert(s.update() == -1);
    assert(s.update() == Sounds::Bell && owner);
    owner = nullptr;
    assert(s.update() == -1 && owner);
    owner = nullptr; // rejected loader read
    assert(s.update() == Sounds::Creak);
    s.release();
    assert(loads == 6 && frees == 6 && cancellations == 1);
}
