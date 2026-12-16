#pragma once

#include "audio/audio.h"

namespace tt::game {

// Make-A-Toon chooses a sound at each room drop. Reuse the existing
// single sound stage while the initial room is visible. Never play a
// hint or wait for an unfinished read during an ordinary preview frame.
class RoomSounds {
public:
    static constexpr int kCount = 5;

    void prepare() {
        if (next_ == kCount) return;
        const char* path = kPaths[next_];
        if (!pending_) {
            audio::prepareSfx(path);
            pending_ = audio::preparedSfx(path);
            if (!pending_) ++next_;
            return;
        }
        bool ready;
        const bool ours = audio::preparedSfx(path, &ready);
        if (ours && !ready) return;
        if (ready) ids_[next_] = audio::loadSfx(path);
        pending_ = false;
        ++next_; // a rejected hint is retried only at the actual drop
    }

    void cancel() {
        if (pending_ && audio::preparedSfx(kPaths[next_])) audio::cancelPreparedSfx();
        pending_ = false;
    }

    void finish() {
        if (dropped_) return;
        for (int i = 0; i < kCount; ++i)
            if (ids_[i] == audio::kInvalidSfx) ids_[i] = audio::loadSfx(kPaths[i]);
        cancel();
        next_ = kCount;
        dropped_ = true;
    }

    audio::SfxId get(int index) const { return ids_[index]; }

    void release() {
        cancel();
        for (auto& id : ids_) {
            if (id != audio::kInvalidSfx) audio::freeSfx(id);
            id = audio::kInvalidSfx;
        }
        next_ = 0;
        dropped_ = false;
    }

private:
    static constexpr const char* kPaths[kCount] = {
        "sdmc:/3ds/toontown3ds/data/audio/mat_crash_boing.tsnd",
        "sdmc:/3ds/toontown3ds/data/audio/mat_crash_glass_boing.tsnd",
        "sdmc:/3ds/toontown3ds/data/audio/mat_crash_wood.tsnd",
        "sdmc:/3ds/toontown3ds/data/audio/mat_crash_wood_boing.tsnd",
        "sdmc:/3ds/toontown3ds/data/audio/mat_crash_wood_glass.tsnd"};
    audio::SfxId ids_[kCount] = {-1, -1, -1, -1, -1};
    int next_ = 0;
    bool pending_ = false, dropped_ = false;
};

} // namespace tt::game
