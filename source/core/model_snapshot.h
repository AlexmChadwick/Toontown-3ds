#pragma once

#include "core/read_snapshot.h"
#include <memory>

namespace tt::data {

// A ticket can own the bytes without retaining a pointer into its Place.
using ModelSnapshot = std::unique_ptr<SnapshotBytes>;

template<class Model>
bool loadModelSnapshot(Model& model, const char* path, ModelSnapshot& snapshot) {
    const bool ok = snapshot && snapshot->revisit(path, [&](FILE* stream) {
        // Only inline TTM1 v1 is self-contained. Let Model::load resolve
        // textures.ttp for pooled files and diagnose unsupported versions.
        unsigned char header[6];
        return std::fread(header, 1, sizeof(header), stream) == sizeof(header) &&
               !std::memcmp(header, "TTM1\x01\0", sizeof(header)) &&
               model.loadFrom(stream, 0, path);
    });
    snapshot.reset(); // close the cursor first and release before any retry
    return ok || model.load(path);
}

} // namespace tt::data
