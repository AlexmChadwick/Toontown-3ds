#pragma once

#include "audio/audio.h"

namespace tt::world {

// Bell and pier creak can both sound at departure. Prepare those before
// the loop and end-of-sail foghorn using the single audio preview.
struct BoatSounds {
    enum Cue { Bell, Creak, Lap, Foghorn, Count };
    static constexpr const char* paths[Count] = {
        "sdmc:/3ds/toontown3ds/data/audio/boat_bell.tsnd",
        "sdmc:/3ds/toontown3ds/data/audio/boat_creak.tsnd",
        "sdmc:/3ds/toontown3ds/data/audio/boat_lap.tsnd",
        "sdmc:/3ds/toontown3ds/data/audio/boat_foghorn.tsnd",
    };
    audio::SfxId get(int cue) const { return ids_[cue]; }

    // Return the index just consumed, or -1 while waiting. On a rejected
    // read the regular load path still gets one chance, as on SD.
    int update() {
        if (next_ == Count || !audio::available()) return -1;
        const char* path = paths[next_];
        if (!pending_) {
            if (audio::canPrepareSfx()) {
                audio::prepareSfx(path);
                pending_ = audio::preparedSfx(path);
                if (pending_) return -1;
            } else if (++busyFrames_ < 30) {
                return -1;
            }
        }
        bool ready = false;
        if (pending_ && audio::preparedSfx(path, &ready) && !ready) return -1;
        pending_ = false;
        busyFrames_ = 0;
        ids_[next_] = audio::loadSfx(path);
        return next_++;
    }

    // Let the second departure cue finish inside the late-join window.
    bool due(int cue, float elapsed, uint8_t bit, uint8_t& fired) const {
        if ((fired & bit) || elapsed < 0.0f) return false;
        const bool expired = elapsed >= 0.75f;
        if (!expired && cue >= next_) return false;
        fired |= bit;
        return !expired && ids_[cue] != audio::kInvalidSfx;
    }

    void release() {
        if (pending_ && audio::preparedSfx(paths[next_])) audio::cancelPreparedSfx();
        for (auto& id : ids_) {
            if (id != audio::kInvalidSfx) audio::freeSfx(id);
            id = audio::kInvalidSfx;
        }
        next_ = busyFrames_ = 0;
        pending_ = false;
    }

private:
    audio::SfxId ids_[Count] = {audio::kInvalidSfx, audio::kInvalidSfx, audio::kInvalidSfx, audio::kInvalidSfx};
    uint8_t next_ = 0, busyFrames_ = 0;
    bool pending_ = false;
};

} // namespace tt::world
