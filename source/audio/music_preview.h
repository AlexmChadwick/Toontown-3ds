#pragma once

#include <cstdint>

namespace tt::audio {
inline constexpr char kBattleTrack[] = "sdmc:/3ds/toontown3ds/data/audio/encntr_general_bg.tsnd";
// Only at boot with immutable game data and the full heap.
void preloadBattleOpening();
// Main thread. One low priority prefix request at a time.
// Ordinary playMusic still works without a ready preview.
void prepareMusic(const char* path);
bool musicPrepared(const char* path);
void cancelPreparedMusic();

class BattleMusic {
public:
    // True requests the place track on exit or after a failed start.
    bool update(bool active, bool stageOpening, uint32_t nowMs);
    void reset();

private:
    uint32_t ticket_ = 0;
    uint32_t requested_ = 0;
    bool entered_ = false;
    bool playing_ = false;
};
}
