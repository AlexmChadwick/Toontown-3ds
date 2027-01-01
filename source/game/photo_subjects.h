// Photo Fun's subjects (DistributedPhotoGame.__setupSubjects): a random Toon on each of the
// hood's PATHS, walking it and posing, with its number in front of its name.
#pragma once

#include <3ds.h>

#include "game/photo_game.h"
#include "world/zone_actors.h"

namespace tt::game {

class PhotoSubjects {
public:
    static constexpr u32 kFirstId = 0x7F00E000u;
    // Once per frame. A null game removes them.
    void update(const PhotoGame* game, world::ZoneActors& actors);

private:
    int spawned_ = 0;
};

} // namespace tt::game
