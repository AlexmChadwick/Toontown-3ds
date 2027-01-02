#pragma once

namespace tt::audio {
inline constexpr char kBattleTrack[] = "sdmc:/3ds/toontown3ds/data/audio/encntr_general_bg.tsnd";
// Only at boot with immutable game data and the full heap.
void preloadBattleOpening();
// Main thread. A bundled track gets at most one low priority request per
// departure. Ordinary playMusic still works without a ready preview.
void prepareMusic(const char* path);
bool musicPrepared(const char* path);
void cancelPreparedMusic();
}
