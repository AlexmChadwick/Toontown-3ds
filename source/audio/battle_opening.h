#pragma once

#include "audio/music_preview.h"
#include "audio/prefill.h"

#include <cstring>
#include <memory>
#include <new>

namespace tt::audio {

// Contact can start a battle on the same tick. Keep just the common
// opening in ordinary heap, without retaining a descriptor, a loader
// ticket or space in the music ring between encounters.
class BattleOpening {
public:
    bool read(FILE* file) {
        bytes_.reset(new(std::nothrow) unsigned char[kMusicPrefix]);
        if (!bytes_ || std::fread(bytes_.get(), 1, kMusicPrefix, file) != kMusicPrefix) {
            bytes_.reset();
            return false;
        }
        return true;
    }

    // The normal reader has already validated the live header. It must
    // resume at exactly the first byte after the prefetched blocks.
    const unsigned char* position(FILE* file, const char* path, const TsndHeader& h, Startup lead) const {
        if (!bytes_ || std::strcmp(path, kBattleTrack) || !matchesPrefix(h, lead, kMusicPrefix) ||
            std::memcmp(bytes_.get(), &h, sizeof(h)) || std::fseek(file, long(kMusicPrefix), SEEK_SET))
            return nullptr;
        return bytes_.get() + h.dataOffset;
    }

private:
    std::unique_ptr<unsigned char[]> bytes_;
};

} // namespace tt::audio
