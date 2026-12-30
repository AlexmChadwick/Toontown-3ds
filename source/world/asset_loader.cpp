#include "core/gpu_sync.h"
#include "world/asset_loader.h"

#include "core/crash.h"
#include "core/data_paths.h"

#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <new>
#include <utility>
#include <unistd.h>

#include "core/log.h"

namespace tt::world {

namespace {

enum class SlotState : u8 { Free, Queued, Loading, Ready, Failed, Cancelled };
enum class Kind : u8 { Model, Anim, Open, ZoneCheck };

bool optional(Kind kind) { return kind == Kind::Open || kind == Kind::ZoneCheck; }

struct Slot {
    SlotState state = SlotState::Free;
    Kind kind = Kind::Model;
    u16 gen = 1;
    u32 seq = 0; // request order (oldest first)
    char path[112] = {};
    AssetLoader::ZoneCheck check = nullptr;
    u32 zone = 0;
    render::Model model;
    render::Anim anim;
    int fd = -1;
    AssetLoader::FileBytes bytes;
    data::ModelSnapshot snapshot;
    size_t prefixBytes = 0; // nonzero keeps the descriptor after this exact read

    void discard() {
        model.unload();
        anim.unload();
        if (fd >= 0) { close(fd); fd = -1; }
    }
};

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
    s.bytes = {};
    s.snapshot.reset();
    s.state = SlotState::Free;
    if (++s.gen == 0) s.gen = 1;
}

// One queued job; false when none. The load runs without the lock.
bool step() {
    Slot* job = nullptr;
    LightLock_Lock(&gLock);
    for (Slot& s : gSlots) {
        if (s.state != SlotState::Queued) continue;
        // Keep speculative work behind visible assets, FIFO within each class.
        if (job && optional(job->kind) != optional(s.kind)) {
            if (!optional(s.kind)) job = &s;
        } else if (!job || static_cast<s32>(s.seq - job->seq) < 0) job = &s;
    }
    if (job) job->state = SlotState::Loading;
    LightLock_Unlock(&gLock);
    if (!job) return false;

    bool ok;
    if (job->kind == Kind::ZoneCheck) {
        ok = job->check(job->zone);
    } else if (job->kind == Kind::Open) {
        job->fd = tt::data::readAsset(job->path, -1, [](const char* path) { return open(path, O_RDONLY); });
        ok = job->fd >= 0;
        if (ok && job->bytes.data) {
            auto& b = job->bytes;
            const size_t limit = job->prefixBytes ? job->prefixBytes : b.capacity;
            while (b.size < limit) {
                const auto n = read(job->fd, b.data.get() + b.size, limit - b.size);
                if (n < 0) ok = false;
                if (n <= 0) break;
                b.size += size_t(n);
            }
            // A whole file needs EOF before capacity. A prefix must stop
            // exactly at the requested byte without probing the next one.
            ok = ok && (job->prefixBytes ? b.size == limit : b.size && b.size < limit);
            if (!ok || !job->prefixBytes) {
                close(job->fd);
                job->fd = -1;
            }
        }
    } else if (job->snapshot) {
        ok = data::loadModelSnapshot(job->model, job->path, job->snapshot);
    } else {
        ok = job->kind == Kind::Model ? job->model.load(job->path) : job->anim.load(job->path);
    }

    LightLock_Lock(&gLock);
    if (job->state == SlotState::Cancelled) { // nobody wants it any more
        LightLock_Unlock(&gLock);
        job->discard();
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

LoadTicket request(Kind kind, const char* path, AssetLoader::FileBytes bytes = {}, size_t prefixBytes = 0,
                   data::ModelSnapshot* snapshot = nullptr, u32 zone = 0, AssetLoader::ZoneCheck check = nullptr) {
    if (!gInit) AssetLoader::init();
    if (gQuit) return kNoTicket;
    LoadTicket t = kNoTicket;
    LightLock_Lock(&gLock);
    for (int i = 0; i < AssetLoader::kSlots && t == kNoTicket; i++) {
        Slot& s = gSlots[i];
        if (s.state != SlotState::Free) continue;
        s.kind = kind;
        s.check = check;
        s.zone = zone;
        s.bytes = std::move(bytes);
        s.prefixBytes = prefixBytes;
        snprintf(s.path, sizeof(s.path), "%s", path);
        if (snapshot && *snapshot && (*snapshot)->matches(path)) s.snapshot = std::move(*snapshot);
        s.seq = ++gSeq;
        s.state = SlotState::Queued;
        t = makeTicket(i);
    }
    LightLock_Unlock(&gLock);
    if (t != kNoTicket) {
        if (gThread) LightEvent_Signal(&gWake);
        // Thread creation can fail under memory pressure. Requests are
        // main-thread only. Complete this one required model or clip in
        // staging, preserving the ordinary take/cancel and GPU fence paths.
        else step();
    }
    return t;
}

// Only the main thread fills slots, so one that is free here stays free until
// its next request. Optional reads check this before allocating their buffer.
bool slotFree() {
    LightLock_Lock(&gLock);
    bool found = false;
    for (const Slot& s : gSlots) found = found || s.state == SlotState::Free;
    LightLock_Unlock(&gLock);
    return found;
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

bool AssetLoader::available() { return gThread != nullptr; }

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
        s.discard();
        freeSlot(s); // invalidate outstanding tickets across shutdown and init
    }
    gInit = false;
}

LoadTicket AssetLoader::requestModel(const char* path) { return request(Kind::Model, path); }
LoadTicket AssetLoader::requestModel(const char* path, data::ModelSnapshot& snapshot) {
    return request(Kind::Model, path, {}, 0, &snapshot);
}
LoadTicket AssetLoader::requestAnim(const char* path) { return request(Kind::Anim, path); }

LoadTicket AssetLoader::requestOpen(const char* path) {
    if (!gThread || !path || !*path || strlen(path) >= sizeof(gSlots[0].path)) return kNoTicket;
    return request(Kind::Open, path);
}

LoadTicket AssetLoader::requestZoneCheck(u32 zone, ZoneCheck check) {
    if (!gThread || !zone || !check) return kNoTicket;
    return request(Kind::ZoneCheck, "", {}, 0, nullptr, zone, check);
}

LoadTicket AssetLoader::requestRead(const char* path) {
    if (!gThread || !path || !*path || strlen(path) >= sizeof(gSlots[0].path) || !slotFree()) return kNoTicket;
    FileBytes bytes;
    bytes.data.reset(new(std::nothrow) u8[FileBytes::capacity]);
    if (!bytes.data) return kNoTicket;
    return request(Kind::Open, path, std::move(bytes));
}

bool AssetLoader::takeRead(LoadTicket t, FileBytes& out) {
    LightLock_Lock(&gLock);
    Slot* s = slotFor(t);
    const bool ok = s && s->kind == Kind::Open && s->state == SlotState::Ready && s->bytes.data && !s->prefixBytes;
    if (ok) {
        out = std::move(s->bytes);
        freeSlot(*s);
    }
    LightLock_Unlock(&gLock);
    return ok;
}

LoadTicket AssetLoader::requestPrefix(const char* path, size_t count) {
    if (!gThread || !path || !*path || strlen(path) >= sizeof(gSlots[0].path) ||
        !count || count > kMaxPrefixBytes || !slotFree()) return kNoTicket;
    FileBytes bytes;
    bytes.data.reset(new(std::nothrow) u8[count]);
    if (!bytes.data) return kNoTicket;
    return request(Kind::Open, path, std::move(bytes), count);
}

int AssetLoader::takePrefix(LoadTicket t, FileBytes& out) {
    LightLock_Lock(&gLock);
    Slot* s = slotFor(t);
    int fd = -1;
    if (s && s->kind == Kind::Open && s->state == SlotState::Ready && s->prefixBytes && s->fd >= 0) {
        fd = s->fd;
        s->fd = -1;
        out = std::move(s->bytes);
        freeSlot(*s);
    }
    LightLock_Unlock(&gLock);
    return fd;
}

int AssetLoader::takeOpen(LoadTicket t) {
    LightLock_Lock(&gLock);
    Slot* s = slotFor(t);
    int fd = -1;
    if (s && s->kind == Kind::Open && s->state == SlotState::Ready && !s->bytes.data) {
        fd = s->fd;
        s->fd = -1;
        freeSlot(*s);
    }
    LightLock_Unlock(&gLock);
    return fd;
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
            s->discard(); // never published, safe to release without the lock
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
