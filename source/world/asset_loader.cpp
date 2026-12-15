#include "core/gpu_sync.h"
#include "world/asset_loader.h"

#include "core/crash.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>

#include "core/log.h"

namespace tt::world {

namespace {

enum class SlotState : u8 { Free, Queued, Loading, Ready, Failed, Cancelled };
enum class Kind : u8 { Model, Anim, Jnt, Bytes, Stat, Head };

struct Slot {
    SlotState state = SlotState::Free;
    Kind kind = Kind::Model;
    u16 gen = 1;
    u32 seq = 0; // request order (oldest first)
    char path[112] = {};
    render::Model model;
    render::Anim anim;
    JntTrack jnt; // heap only (JntTrack::load mallocs); no linear guard needed
    uint8_t* bytes = nullptr; // Kind::Bytes: the whole file (malloc), nullptr when it is absent
    u32 size = 0;
    u32 total = 0;                         // Kind::Head: the file's size
    u32 headBytes = 0;                     // Kind::Head
    AssetLoader::HeadSizer sizer = nullptr; // Kind::Head
};

constexpr long kMaxBytes = 1 << 20;

// Kind::Bytes: the whole file in one unbuffered read. A missing file is a result (Ready with
// no bytes), so the main thread does not probe the SD card for it again.
bool readBytes(Slot& s) {
    s.bytes = nullptr;
    s.size = 0;
    FILE* f = fopen(s.path, "rb");
    if (!f) return true;
    setvbuf(f, nullptr, _IONBF, 0);
    const long size = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;
    bool ok = size >= 0 && size <= kMaxBytes && fseek(f, 0, SEEK_SET) == 0;
    uint8_t* data = ok ? static_cast<uint8_t*>(malloc(size_t(size ? size : 1))) : nullptr;
    ok = data && (size == 0 || fread(data, 1, size_t(size), f) == size_t(size));
    fclose(f);
    if (!ok) {
        free(data);
        return false;
    }
    s.bytes = data;
    s.size = u32(size);
    return true;
}

// Kind::Head: the head, then the prefix the sizer asks for, in at most two unbuffered reads.
bool readHead(Slot& s) {
    s.bytes = nullptr;
    s.size = 0;
    s.total = 0;
    FILE* f = fopen(s.path, "rb");
    if (!f) return true;
    setvbuf(f, nullptr, _IONBF, 0);
    const long size = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;
    uint8_t head[128];
    bool ok = s.headBytes && s.headBytes <= sizeof(head) && size >= long(s.headBytes) && size <= 0x7FFFFFFF &&
              fseek(f, 0, SEEK_SET) == 0 && fread(head, 1, s.headBytes, f) == s.headBytes;
    u32 n = ok ? s.sizer(head, u32(size)) : 0;
    if (n < s.headBytes || n > u32(size) || n > u32(kMaxBytes)) n = s.headBytes;
    uint8_t* data = ok ? static_cast<uint8_t*>(malloc(n)) : nullptr;
    ok = data != nullptr;
    if (ok) {
        memcpy(data, head, s.headBytes);
        ok = n == s.headBytes || fread(data + s.headBytes, 1, n - s.headBytes, f) == n - s.headBytes;
    }
    fclose(f);
    if (!ok) {
        free(data);
        return false;
    }
    s.bytes = data;
    s.size = n;
    s.total = u32(size);
    return true;
}

// Kind::Stat: does the file exist (size 1 / 0). Always a result.
bool statFile(Slot& s) {
    struct stat st;
    s.bytes = nullptr;
    s.size = stat(s.path, &st) == 0 ? 1u : 0u;
    return true;
}

void freeBytes(Slot& s) {
    free(s.bytes);
    s.bytes = nullptr;
    s.size = 0;
}

Slot gSlots[AssetLoader::kSlots];
LightLock gLock;
LightEvent gWake;
Thread gThread = nullptr;
volatile bool gQuit = false;
bool gInit = false;
u32 gSeq = 0;

LoadTicket makeTicket(int index) { return (static_cast<u32>(gSlots[index].gen) << 8) | static_cast<u32>(index + 1); }

Slot* slotFor(LoadTicket t) {
    const int idx = static_cast<int>(t & 0xFF) - 1;
    if (t == kNoTicket || idx < 0 || idx >= AssetLoader::kSlots) return nullptr;
    Slot& s = gSlots[idx];
    if (s.gen != (t >> 8) || s.state == SlotState::Free || s.state == SlotState::Cancelled) return nullptr;
    return &s;
}

void freeSlot(Slot& s) { // lock held; staging already empty
    s.state = SlotState::Free;
    if (++s.gen == 0) s.gen = 1;
}

// One queued job; false when none. The load runs without the lock.
bool step() {
    Slot* job = nullptr;
    LightLock_Lock(&gLock);
    for (Slot& s : gSlots) {
        if (s.state == SlotState::Queued && (!job || static_cast<s32>(s.seq - job->seq) < 0)) job = &s;
    }
    if (job) job->state = SlotState::Loading;
    LightLock_Unlock(&gLock);
    if (!job) return false;

    const bool ok = job->kind == Kind::Model ? job->model.load(job->path)
                  : job->kind == Kind::Anim  ? job->anim.load(job->path)
                  : job->kind == Kind::Jnt   ? job->jnt.load(job->path)
                  : job->kind == Kind::Stat  ? statFile(*job)
                  : job->kind == Kind::Head  ? readHead(*job)
                                             : readBytes(*job);

    LightLock_Lock(&gLock);
    if (job->state == SlotState::Cancelled) { // nobody wants it any more
        LightLock_Unlock(&gLock);
        job->model.unload(); // takes the linear guard itself
        job->anim.unload();
        job->jnt.unload();
        freeBytes(*job);
        LightLock_Lock(&gLock);
        freeSlot(*job);
    } else {
        job->state = ok ? SlotState::Ready : SlotState::Failed;
    }
    LightLock_Unlock(&gLock);
    return true;
}

void loaderMain(void*) {
    tt::crash::installForThisThread(); // a fault here shows the crash screen, not a silent exit
    while (!gQuit) {
        if (!step()) LightEvent_Wait(&gWake);
    }
}

LoadTicket request(Kind kind, const char* path, u32 headBytes = 0, AssetLoader::HeadSizer sizer = nullptr) {
    if (!gInit) AssetLoader::init();
    LoadTicket t = kNoTicket;
    LightLock_Lock(&gLock);
    for (int i = 0; i < AssetLoader::kSlots && t == kNoTicket; i++) {
        Slot& s = gSlots[i];
        if (s.state != SlotState::Free) continue;
        s.kind = kind;
        s.headBytes = headBytes;
        s.sizer = sizer;
        snprintf(s.path, sizeof(s.path), "%s", path);
        s.seq = ++gSeq;
        s.state = SlotState::Queued;
        t = makeTicket(i);
    }
    LightLock_Unlock(&gLock);
    if (t != kNoTicket) LightEvent_Signal(&gWake);
    return t;
}

} // namespace

void AssetLoader::init() {
    if (gInit) return;
    gInit = true;
    gQuit = false;
    LightLock_Init(&gLock);
    LightEvent_Init(&gWake, RESET_ONESHOT);
    // Main thread runs at 0x30; 0x31 only runs while it waits (vsync/GPU), so loading never
    // takes frame time. Core 0 = the Old 3DS application core.
    gThread = threadCreate(loaderMain, nullptr, 16 * 1024, 0x31, 0, false);
    if (!gThread) TT_LOG("assets: loader thread failed");
}

void AssetLoader::shutdown() {
    if (!gInit) return;
    if (gThread) {
        gQuit = true;
        LightEvent_Signal(&gWake);
        const bool joined = ::tt::gpu::joinBounded(gThread, "asset loader", 2000ULL * 1000 * 1000);
        gThread = nullptr;
        if (!joined) return; // still loading into a slot: leave the slots to the process exit
    }
    for (Slot& s : gSlots) {
        s.model.unload();
        s.anim.unload();
        s.jnt.unload();
        freeBytes(s);
        s.state = SlotState::Free;
    }
    gInit = false;
}

LoadTicket AssetLoader::requestModel(const char* path) { return request(Kind::Model, path); }
LoadTicket AssetLoader::requestAnim(const char* path) { return request(Kind::Anim, path); }
LoadTicket AssetLoader::requestJnt(const char* path) { return request(Kind::Jnt, path); }
LoadTicket AssetLoader::requestBytes(const char* path) { return request(Kind::Bytes, path); }
LoadTicket AssetLoader::requestExists(const char* path) { return request(Kind::Stat, path); }
LoadTicket AssetLoader::requestHead(const char* path, u32 headBytes, HeadSizer sizer) {
    return sizer ? request(Kind::Head, path, headBytes, sizer) : kNoTicket;
}

bool AssetLoader::takeHead(LoadTicket t, uint8_t*& data, u32& size, u32& fileSize) {
    LightLock_Lock(&gLock);
    Slot* s = slotFor(t);
    const bool ok = s && s->kind == Kind::Head && s->state == SlotState::Ready;
    if (ok) {
        data = s->bytes;
        size = s->size;
        fileSize = s->total;
        s->bytes = nullptr;
        s->size = 0;
        freeSlot(*s);
    }
    LightLock_Unlock(&gLock);
    return ok;
}

bool AssetLoader::takeExists(LoadTicket t, bool& exists) {
    LightLock_Lock(&gLock);
    Slot* s = slotFor(t);
    const bool ok = s && s->kind == Kind::Stat && s->state == SlotState::Ready;
    if (ok) {
        exists = s->size != 0;
        s->size = 0;
        freeSlot(*s);
    }
    LightLock_Unlock(&gLock);
    return ok;
}

bool AssetLoader::takeBytes(LoadTicket t, uint8_t*& data, u32& size) {
    LightLock_Lock(&gLock);
    Slot* s = slotFor(t);
    const bool ok = s && s->kind == Kind::Bytes && s->state == SlotState::Ready;
    if (ok) {
        data = s->bytes;
        size = s->size;
        s->bytes = nullptr;
        s->size = 0;
        freeSlot(*s);
    }
    LightLock_Unlock(&gLock);
    return ok;
}

LoadStatus AssetLoader::poll(LoadTicket t) {
    LightLock_Lock(&gLock);
    const Slot* s = slotFor(t);
    LoadStatus r = LoadStatus::Invalid;
    if (s) {
        r = s->state == SlotState::Ready ? LoadStatus::Ready
            : s->state == SlotState::Failed ? LoadStatus::Failed
                                            : LoadStatus::Pending;
    }
    LightLock_Unlock(&gLock);
    return r;
}

bool AssetLoader::takeModel(LoadTicket t, render::Model& dst) {
    LightLock_Lock(&gLock);
    Slot* s = slotFor(t);
    const bool ok = s && s->kind == Kind::Model && s->state == SlotState::Ready;
    if (ok) {
        dst.swap(s->model); // no allocation, no GPU work
        freeSlot(*s);
    }
    LightLock_Unlock(&gLock);
    return ok;
}

bool AssetLoader::finishModel(LoadTicket& t, render::Model& dst, const char* path, u32 maxMs) {
    if (t != kNoTicket) {
        LoadStatus st = poll(t);
        for (u32 waited = 0; st == LoadStatus::Pending && waited < maxMs; waited += 2) {
            svcSleepThread(2000000LL);
            st = poll(t);
        }
        if (!(st == LoadStatus::Ready && !dst.loaded() && takeModel(t, dst))) cancel(t);
        t = kNoTicket;
    }
    if (!dst.loaded() && path) dst.load(path);
    return dst.loaded();
}

bool AssetLoader::takeAnim(LoadTicket t, render::Anim& dst) {
    LightLock_Lock(&gLock);
    Slot* s = slotFor(t);
    const bool ok = s && s->kind == Kind::Anim && s->state == SlotState::Ready;
    if (ok) {
        dst.swap(s->anim);
        freeSlot(*s);
    }
    LightLock_Unlock(&gLock);
    return ok;
}

bool AssetLoader::takeJnt(LoadTicket t, JntTrack& dst) {
    LightLock_Lock(&gLock);
    Slot* s = slotFor(t);
    const bool ok = s && s->kind == Kind::Jnt && s->state == SlotState::Ready;
    if (ok) {
        dst.swap(s->jnt);
        freeSlot(*s);
    }
    LightLock_Unlock(&gLock);
    return ok;
}

void AssetLoader::cancel(LoadTicket t) {
    LightLock_Lock(&gLock);
    Slot* s = slotFor(t);
    if (s) {
        if (s->state == SlotState::Loading) {
            s->state = SlotState::Cancelled; // the loader frees it
        } else if (s->state == SlotState::Queued || s->state == SlotState::Failed) {
            freeSlot(*s);
        } else if (s->state == SlotState::Ready) {
            LightLock_Unlock(&gLock);
            s->model.unload(); // staging only: never drawn, safe to free now
            s->anim.unload();
            s->jnt.unload();
            freeBytes(*s);
            LightLock_Lock(&gLock);
            freeSlot(*s);
        }
    }
    LightLock_Unlock(&gLock);
}

int AssetLoader::pending() {
    int n = 0;
    LightLock_Lock(&gLock);
    for (const Slot& s : gSlots) n += s.state == SlotState::Queued || s.state == SlotState::Loading;
    LightLock_Unlock(&gLock);
    return n;
}

} // namespace tt::world
