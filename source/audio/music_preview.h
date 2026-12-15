#pragma once

namespace tt::audio {
// Main thread. A bundled track gets at most one low priority request per
// departure. Ordinary playMusic still works without a ready preview.
void prepareMusic(const char* path);
bool musicPrepared(const char* path);
void cancelPreparedMusic();
}
