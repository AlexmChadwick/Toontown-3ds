// Whole small zone files read ahead on the shared AssetLoader while a departure movie plays.
//
// A street's first arrival read its .tsb, .tsp, .kkd, .tap and .tmap on the main thread inside
// the load frame (about 200 ms of SD opens and reads in Old Azahar). Each system names the files
// its setZone will read (`request`, main thread, every departure frame: a busy loader is retried)
// and setZone reads them through `readAll` / `AheadFile`, which take the read-ahead bytes, wait a
// little for a read in flight, and otherwise read on this thread as before. A missing file is
// remembered as missing, so it is not probed again. `dropAll` frees whatever nobody took.
#pragma once

#include <3ds.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace tt::world::file_ahead {

void request(const char* path);
// The whole file in a malloc'd buffer the caller frees; false when it is absent or unreadable.
bool readAll(const char* path, uint8_t*& data, size_t& size, size_t maxSize = 1u << 20);
void dropAll();

} // namespace tt::world::file_ahead

namespace tt::world {

// fopen replacement: a read-ahead file is served from memory (fmemopen), else fopen.
class AheadFile {
public:
    AheadFile(const char* path, const char* mode);
    ~AheadFile();
    AheadFile(const AheadFile&) = delete;
    AheadFile& operator=(const AheadFile&) = delete;
    FILE* get() const { return f_; }
    bool readAhead() const { return data_ != nullptr; }

private:
    FILE* f_ = nullptr;
    uint8_t* data_ = nullptr;
};

} // namespace tt::world
