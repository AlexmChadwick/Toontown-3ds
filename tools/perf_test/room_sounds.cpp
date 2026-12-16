#include "game/room_sounds.h"

#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>

using tt::game::RoomSounds;

namespace {
std::string stage;
bool ready, disabled;
int live, loads, attempts, cancels, disk;
void clear() {
    assert(stage.empty() && live == 0);
    ready = disabled = false;
    loads = attempts = cancels = disk = 0;
}
} // namespace

namespace tt::audio {
void prepareSfx(const char* path) {
    ++attempts;
    if (stage.empty() && !disabled) {
        stage = path;
        ready = false;
    }
}
bool preparedSfx(const char* path, bool* done) {
    if (done) *done = ready && stage == path;
    return stage == path;
}
void cancelPreparedSfx() {
    ++cancels;
    stage.clear();
}
SfxId loadSfx(const char* path) {
    if (stage != path || !ready) ++disk;
    if (stage == path) stage.clear();
    ++loads;
    if (disabled) return kInvalidSfx;
    ++live;
    return loads;
}
void freeSfx(SfxId id) {
    assert(id > 0 && live > 0);
    --live;
}
} // namespace tt::audio

int main() {
    RoomSounds sounds;
    for (int frames = 0; frames <= 24; ++frames) {
        clear();
        for (int i = 0; i < frames; ++i) {
            if (i % 4 == 3) ready = true;
            sounds.prepare();
        }
        assert(!disk);
        const int hinted = live;
        sounds.finish(); // allow a fast tap at every point in preparation
        sounds.finish();
        assert(live == 5 && loads == 5 && disk == 5 - hinted && stage.empty());
        if (frames >= 20) assert(!disk);
        for (int i = 0; i < RoomSounds::kCount; ++i) assert(sounds.get(i) == i + 1);
        sounds.release();
        sounds.release();
    }
    clear();
    sounds.prepare();
    sounds.cancel();
    assert(cancels == 1 && stage.empty());
    sounds.prepare();
    stage = "other.tsnd"; // owner replaced by another cue
    sounds.cancel();
    sounds.release();
    assert(cancels == 1 && stage == "other.tsnd");
    for (int i = 0; i < 30; ++i) sounds.prepare();
    assert(attempts == 7 && stage == "other.tsnd");
    sounds.finish();
    assert(disk == 5 && stage == "other.tsnd");
    sounds.release();
    stage.clear();
    clear();
    disabled = true;
    for (int i = 0; i < 30; ++i) sounds.prepare();
    assert(attempts == 5 && !loads);
    sounds.finish();
    sounds.finish();
    assert(loads == 5 && !live);
    sounds.release();
    clear();
    std::puts("Room sounds: every early tap, reuse, cancellation, unrelated hints and disabled audio PASS");
}
