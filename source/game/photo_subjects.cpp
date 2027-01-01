#include "game/photo_subjects.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/log.h"
#include "game/name_tables.h"
#include "world/toon_dna.h"

namespace tt::game {

namespace {

// newToonRandom, unseeded upstream.
void randomToon(uint8_t (&dnaNet)[world::kDnaNetStringSize], char (&name)[48]) {
    world::MakeAToonChoice c;
    c.species = world::Species(rand() % int(world::Species::Count));
    c.headVariant = uint8_t(rand() % world::headVariantCount(c.species));
    c.torsoSize = uint8_t(rand() % 3);
    c.legSize = uint8_t(rand() % 3);
    c.gender = rand() % 2 ? world::Gender::Male : world::Gender::Female;
    c.headColor = c.armColor = c.legColor =
        world::matColor(c.gender, uint8_t(rand() % world::matColorCount(c.gender)));
    c.shirt = uint8_t(rand() % world::matShirtCount(c.gender));
    c.bottom = uint8_t(rand() % world::matBottomCount(c.gender));
    world::ToonDna d;
    if (!world::buildMakeAToon(c, &d)) d = world::defaultToonDna();
    world::makeNetString(d, dnaNet);
    int16_t parts[4];
    uint8_t flags[4];
    randomPattern(c.gender == world::Gender::Male, parts, flags);
    buildPatternName(parts[0], flags[0], parts[1], flags[1], parts[2], flags[2], parts[3], flags[3], name,
                     sizeof name);
}

} // namespace

void PhotoSubjects::update(const PhotoGame* game, world::ZoneActors& actors) {
    const int want = game ? game->numSubjects() : 0;
    float x = 0, y = 0, z = 0, h = 0;
    const char* clip = "neutral";
    if (want != spawned_) {
        for (int i = 0; i < spawned_; i++) actors.despawnLocalNpc(kFirstId + i);
        spawned_ = 0;
        for (int i = 0; i < want && i < 8; i++) {
            uint8_t dnaNet[world::kDnaNetStringSize];
            char name[48];
            randomToon(dnaNet, name);
            game->subjectPose(i, &x, &y, &z, &h, &clip);
            char label[48];
            snprintf(label, sizeof label, "Toon %d  %.36s", i + 1, name);
            if (actors.spawnLocalNpc(kFirstId + i, label, dnaNet, x, y, z, h, photogame::kSubjectTagRange))
                spawned_ = i + 1;
        }
        TT_LOG("photo: %d subjects", spawned_);
    }
    for (int i = 0; i < spawned_; i++) {
        if (!game->subjectPose(i, &x, &y, &z, &h, &clip)) continue;
        actors.setNpcPose(kFirstId + i, x, y, z, h);
        world::ToonAnim anim = world::toonAnimByName(clip);
        if (!strcmp(clip, "running-jump")) anim = world::kAnimJump;
        actors.setNpcAnim(kFirstId + i, anim, 1.0f);
    }
}

} // namespace tt::game
