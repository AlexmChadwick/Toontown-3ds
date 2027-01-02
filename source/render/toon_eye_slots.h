#pragma once

#include "render/model.h"
#include <cstring>

namespace tt::render {

// Early SD Toon parts predate the eyelid slots in bake_toon.py. Restore
// only complete, untagged sets while the texture names are still available.
// Keep the exact batch and vertex order for animated dog heads.
inline void restoreToonEyeSlots(const char* path, Batch* batches, u16 count, const TexEntry* textures, u16 numTextures) {
    constexpr char prefix[] = "sdmc:/3ds/toontown3ds/data/toon/";
    if (std::strncmp(path, prefix, sizeof(prefix) - 1)) return;
    const char* file = path + sizeof(prefix) - 1;
    if (!std::strncmp(file, "lashes_", 7)) {
        // The old file has only the open lashes. Hide them on close.
        if (count == 1 && numTextures == 1 && !batches[0].texSlot && batches[0].texture == 0 &&
            batches[0].blend == kBlendAlphaTest && !batches[0].layer && !batches[0].tint &&
            !std::strncmp(textures[0].name, "avatar_palette_2tlla_1", 32))
            batches[0].texSlot = 7;
        return;
    }
    if (std::strncmp(file, "head_", 5)) return;

    Batch* eyes = nullptr;
    Batch* pupils[2] = {}; // horses can have two pupil batches
    int n = 0;
    for (u16 i = 0; i < count; ++i) {
        Batch& b = batches[i];
        if (b.texSlot) return;
        if (b.blend == kBlendOpaque && !b.layer) continue;
        if (b.blend != kBlendAlphaTest || b.tint || b.texture >= numTextures) return;
        const TexEntry& t = textures[b.texture];
        if (t.width != 64 || t.height != 64) return;
        if (!eyes && b.layer == 1 && !std::strncmp(t.name, "eyes", sizeof(t.name))) {
            eyes = &b;
            continue;
        }
        // The default dog uses layer zero. Some species use a palette
        // for one or both pupils instead of a dedicated pupil texture.
        const bool pupil = (b.layer == 2 || b.layer == 0) && !std::strncmp(t.name, "pupils", sizeof(t.name));
        const bool palette = b.layer == 2 && !std::strncmp(t.name, "avatar_palette_2tmla_1", sizeof(t.name));
        if (n == 2 || (!pupil && !palette)) return;
        pupils[n++] = &b;
    }
    if (!eyes || !n) return;
    eyes->texSlot = 5;
    for (int i = 0; i < n; ++i) pupils[i]->texSlot = 6;
}

} // namespace tt::render
