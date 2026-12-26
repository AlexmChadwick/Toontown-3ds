#pragma once

#include "audio/tsnd.h"
#include <cstring>

namespace tt::audio {

// One optional lookahead on the main thread. The payload is read straight
// into its final linear allocation. No sound slot or voice is claimed here.
struct SfxStage {
    static constexpr uint32_t kChunk = 16 * 1024;
    char path[96]{};
    FILE* file = nullptr;
    SfxPrefix prefix{};
    uint8_t* data = nullptr;
    uint32_t offset = 0;

    bool ready() const { return data && offset == prefix.header.blockBytes; }

    void queue(const char* name) {
        if (path[0] || !name || strlen(name) >= sizeof(path)) return;
        strcpy(path, name);
    }

    // At most one open, prefix, or payload chunk per frame. On failure the
    // owner cancels the stage and the ordinary synchronous path remains valid.
    template<class Allocate>
    bool advance(Allocate allocate) {
        if (!path[0] || ready()) return true;
        if (!file) {
            file = fopen(path, "rb");
            if (!file) return false;
            setvbuf(file, nullptr, _IONBF, 0);
            return true;
        }
        if (!data) {
            if (!readSfxPrefix(file, prefix)) return false;
            data = allocate(prefix.header);
            return data != nullptr;
        }
        return readChunk(kChunk);
    }

    bool readChunk(uint32_t limit) {
        if (!file || !data || offset >= prefix.header.blockBytes || !limit) return false;
        const uint32_t left = prefix.header.blockBytes - offset;
        const uint32_t count = left < limit ? left : limit;
        if (fread(data + offset, 1, count, file) != count) return false;
        offset += count;
        if (ready()) {
            fclose(file);
            file = nullptr;
        }
        return true;
    }

    // Transfer ownership to the cache or to the cancellation path.
    uint8_t* release() {
        if (file) fclose(file);
        uint8_t* result = data;
        file = nullptr;
        data = nullptr;
        offset = 0;
        path[0] = '\0';
        return result;
    }
};

} // namespace tt::audio
