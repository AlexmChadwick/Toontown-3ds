#pragma once

#include "audio/audio.h"
#include <cstdio>
#include <cstring>

namespace tt::world {

// The optional audio stage owns only bytes. Even with a full sound cache
// we can request them now and leave replacement to the playback event.
template<class Slots>
void prepareBattleCue(const Slots& slots, const char* name) {
    for (const auto& slot : slots)
        if (slot.id != audio::kInvalidSfx && !std::strcmp(slot.name, name)) return;
    char path[80]; // matches BattleFx::playCue and fits a Cog's 31-byte stem
    const int n = std::snprintf(path, sizeof(path), "sdmc:/3ds/toontown3ds/data/audio/%s.tsnd", name);
    if (n > 0 && n < int(sizeof(path))) audio::prepareSfx(path);
}

} // namespace tt::world
