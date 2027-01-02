#pragma once

#include "core/data_paths.h"
#include "core/read_snapshot.h"

namespace tt::world {

// Read at most four 48 KiB effects for one destination. Sound IDs, DSP
// memory and active voices stay on the main thread until the actual visit.
struct PlaygroundSounds {
    static constexpr const char* kWater[] = {
        "sdmc:/3ds/toontown3ds/data/audio/swim_stroke.tsnd",
        "sdmc:/3ds/toontown3ds/data/audio/underwater.tsnd",
        "sdmc:/3ds/toontown3ds/data/audio/submerge.tsnd",
    };

    struct List { const char* const* paths; int count; };
    static List ambient(unsigned zone) {
        static const char* const kTt[] = {"romfs:/baked/audio/amb_tt_bird1.tsnd", "romfs:/baked/audio/amb_tt_bird2.tsnd",
                                          "romfs:/baked/audio/amb_tt_bird3.tsnd"};
        static const char* const kDd[] = {"sdmc:/3ds/toontown3ds/data/audio/amb_dd_seagull.tsnd"};
        static const char* const kBr[] = {"sdmc:/3ds/toontown3ds/data/audio/amb_br_wind1.tsnd",
                                          "sdmc:/3ds/toontown3ds/data/audio/amb_br_wind2.tsnd",
                                          "sdmc:/3ds/toontown3ds/data/audio/amb_br_wind3.tsnd"};
        static const char* const kDg[] = {"sdmc:/3ds/toontown3ds/data/audio/amb_dg_bird1.tsnd",
                                          "sdmc:/3ds/toontown3ds/data/audio/amb_dg_bird2.tsnd",
                                          "sdmc:/3ds/toontown3ds/data/audio/amb_dg_bird3.tsnd",
                                          "sdmc:/3ds/toontown3ds/data/audio/amb_dg_bird4.tsnd"};
        switch (zone) {
        case 2000: return {kTt, 3};
        case 1000: return {kDd, 1};
        case 3000: return {kBr, 3};
        case 5000: return {kDg, 4};
        default: return {nullptr, 0};
        }
    }

    data::SnapshotBytes swim[3], outside[4];

    // Only the preview worker calls this, on a fresh destination.
    void prepare(unsigned zone) {
        if (!data::bundled || zone == 2000) return; // resident birds
        if (zone == 1000 || zone == 6000)
            for (int i = 0; i < 3; ++i) swim[i].read(kWater[i], 48 * 1024);
        const auto list = ambient(zone);
        for (int i = 0; i < list.count; ++i) outside[i].read(list.paths[i], 48 * 1024);
    }
};

} // namespace tt::world
