#pragma once

#include <cstring>

namespace tt::render {

// Earlier playgrounds omitted the finer ground sampler flag. Streets can reuse
// the same textures without requesting it. Only the near playground uses it.
inline bool legacyGround(unsigned branch, unsigned width, unsigned height, unsigned levels, const char* name) {
    if (width != height) return false;
    if (width == 64 && levels == 4) {
        if (branch == 1000) return !std::strncmp(name, "grassDD", 32);
        if (branch == 2000) return !std::strncmp(name, "grassTT", 32) || !std::strncmp(name, "trollly_pave_tile", 32);
    }
    if (width == 128 && levels == 5) {
        if (branch == 3000) return !std::strncmp(name, "cobblestone_blue", 32);
        if (branch == 4000) return !std::strncmp(name, "cobblestone_pink", 32);
        if (branch == 9000) return !std::strncmp(name, "cobblestone_purple", 32);
    }
    return false;
}

} // namespace tt::render
