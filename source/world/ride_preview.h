#pragma once

#include "core/data_paths.h"
#include "core/model_snapshot.h"
#include <new>

namespace tt::world {

// One immutable destination, at most 384 KiB of file bytes. The preview
// worker touches neither collision nor live station, boat or loader state.
struct RidePreview {
    static constexpr const char* kBoat = "sdmc:/3ds/toontown3ds/data/zones/1000_boat.ttm";
    static constexpr const char* kPiers[] = {
        "sdmc:/3ds/toontown3ds/data/zones/1000_pier_east.ttm",
        "sdmc:/3ds/toontown3ds/data/zones/1000_pier_west.ttm",
    };
    static void trolleyPath(unsigned zone, char (&path)[80]) {
        std::snprintf(path, sizeof(path), "sdmc:/3ds/toontown3ds/data/zones/%u_trolley.ttm", zone);
    }

    data::ModelSnapshot trolley, boat, piers[2];

    void prepare(unsigned zone, unsigned retainedTrolleyZone = 0) {
        *this = {};
        if (!data::bundled) return;
        // Central's car is already covered by the shared boot cache.
        if (zone != 1000 && zone != 3000 && zone != 4000 && zone != 5000 && zone != 9000) return;
        if (zone != retainedTrolleyZone) {
            char path[80];
            trolleyPath(zone, path);
            trolley = readModel(path, 256 * 1024);
        }
        if (zone == 1000) {
            for (int i = 0; i < 2; ++i) piers[i] = readModel(kPiers[i], 32 * 1024);
            boat = readModel(kBoat, 64 * 1024);
        }
    }

private:
    static data::ModelSnapshot readModel(const char* path, size_t limit) {
        data::ModelSnapshot result(new(std::nothrow) data::SnapshotBytes);
        if (!result || !result->read(path, limit)) return {};
        return result;
    }
};

} // namespace tt::world
