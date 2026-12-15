#include "world/file_ahead.h"

#include <cstdlib>
#include <cstring>

#include "core/log.h"
#include "world/asset_loader.h"

namespace tt::world::file_ahead {
namespace {

struct Entry {
    char path[96] = {};
    LoadTicket ticket = kNoTicket;
};

constexpr int kEntries = 12;
constexpr u32 kWaitMs = 500;
Entry gEntries[kEntries];

Entry* find(const char* path) {
    for (Entry& e : gEntries)
        if (e.path[0] && !strcmp(e.path, path)) return &e;
    return nullptr;
}

void clear(Entry& e) {
    if (e.ticket != kNoTicket) AssetLoader::cancel(e.ticket);
    e = Entry{};
}

// 1 taken (data may be nullptr: absent), 0 not read ahead, -1 read ahead but failed.
int take(const char* path, uint8_t*& data, u32& size) {
    Entry* e = find(path);
    if (!e || e->ticket == kNoTicket) {
        if (e) clear(*e);
        return 0;
    }
    LoadStatus st = AssetLoader::poll(e->ticket);
    u32 waited = 0;
    for (; st == LoadStatus::Pending && waited < kWaitMs; waited += 2) {
        svcSleepThread(2000000LL);
        st = AssetLoader::poll(e->ticket);
    }
    const bool ok = st == LoadStatus::Ready && AssetLoader::takeBytes(e->ticket, data, size);
    if (ok) e->ticket = kNoTicket;
    TT_LOG("file ahead: %s %s%s", path, ok ? (data ? "read ahead" : "absent") : "not ready",
           waited ? " after a wait" : "");
    clear(*e);
    return ok ? 1 : -1;
}

} // namespace

void request(const char* path) {
    Entry* e = find(path);
    if (e && e->ticket != kNoTicket) return;
    if (!e) {
        for (Entry& f : gEntries)
            if (!f.path[0]) {
                e = &f;
                break;
            }
        if (!e) return;
        snprintf(e->path, sizeof(e->path), "%s", path);
    }
    e->ticket = AssetLoader::requestBytes(path); // every slot busy: asked again next frame
}

void dropAll() {
    for (Entry& e : gEntries)
        if (e.path[0]) clear(e);
}

bool readAll(const char* path, uint8_t*& data, size_t& size, size_t maxSize) {
    data = nullptr;
    size = 0;
    uint8_t* bytes = nullptr;
    u32 n = 0;
    const int r = take(path, bytes, n);
    if (r == 1) {
        if (bytes && n <= maxSize) {
            data = bytes;
            size = n;
            return true;
        }
        free(bytes);
        return false;
    }
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    setvbuf(f, nullptr, _IONBF, 0);
    const long len = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;
    bool ok = len >= 0 && size_t(len) <= maxSize && fseek(f, 0, SEEK_SET) == 0;
    bytes = ok ? static_cast<uint8_t*>(malloc(size_t(len ? len : 1))) : nullptr;
    ok = bytes && (len == 0 || fread(bytes, 1, size_t(len), f) == size_t(len));
    fclose(f);
    if (!ok) {
        free(bytes);
        return false;
    }
    data = bytes;
    size = size_t(len);
    return true;
}

} // namespace tt::world::file_ahead

namespace tt::world {

AheadFile::AheadFile(const char* path, const char* mode) {
    uint8_t* bytes = nullptr;
    u32 n = 0;
    const int r = file_ahead::take(path, bytes, n);
    if (r == 1) {
        if (!bytes) return; // absent, as fopen would say
        // fmemopen needs a non-empty buffer; an empty file reads as end of file either way.
        f_ = n ? fmemopen(bytes, n, mode) : nullptr;
        if (f_) {
            data_ = bytes;
            return;
        }
        free(bytes);
    }
    f_ = fopen(path, mode);
}

AheadFile::~AheadFile() {
    if (f_) fclose(f_);
    free(data_);
}

} // namespace tt::world
