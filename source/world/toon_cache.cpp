#include "core/gpu_sync.h"
#include "world/toon_cache.h"

#include "core/crash.h"

#include <cstdlib>
#include <initializer_list>
#include <new>
#include <cstring>
#include <sys/stat.h>

#include "core/log.h"
#include "core/memory.h"


namespace tt::world {

namespace {

const char* const kDirs[] = {"sdmc:/3ds/toontown3ds/data/toon", "romfs:/baked/toon"};
// Clip names as baked; order matches ToonAnim (toon_avatar.h).


struct TtxHeader {
    char magic[4];
    u16 version;
    u16 numTextures;
    u16 counts[4];
    u32 mapOffset;
    u32 texOffset;
    u32 reserved[2];
};
static_assert(sizeof(TtxHeader) == 32, "must match bake_toon.py write_ttx");

u32 textureCost(const render::TexEntry& entry);

bool fileExists(const char* path) {
    struct stat st;
    return stat(path, &st) == 0;
}

struct Lock {
    explicit Lock(LightLock& l) : l_(l) { LightLock_Lock(&l_); }
    ~Lock() { LightLock_Unlock(&l_); }
    LightLock& l_;
};

u32 msSince(u64 t0) { return static_cast<u32>((svcGetSystemTick() - t0) / (SYSCLOCK_ARM11 / 1000)); }

} // namespace

bool ToonLook::ready() const {
    if (!valid()) return false;
    for (const ToonPart* p : {legs, torso, head}) {
        if (p->state != SlotState::Ready) return false;
    }
    if (lashes && lashes->state == SlotState::Queued) return false;
    for (const ToonClothing* c : clothes) {
        if (c && c->state == SlotState::Queued) return false;
    }
    return true;
}

void ToonLook::slotTextures(const C3D_Tex* out[render::kTexSlotCount]) const {
    for (u32 s = 0; s < render::kTexSlotCount; s++) {
        out[s] = clothes[s] && clothes[s]->state == SlotState::Ready ? &clothes[s]->tex : nullptr;
    }
}

bool ToonCache::findFile(const char* file, char* out, size_t outSize) const {
    for (const char* dir : kDirs) {
        snprintf(out, outSize, "%s/%s", dir, file);
        if (fileExists(out)) return true;
    }
    return false;
}

// Only the loader fills this append-only arena. The draw thread never
// searches it or touches storage. A released look can reuse the same bytes
// on re-entry without retaining any GPU allocation or open file.
struct ToonCache::MotionStore {
    struct Entry {
        char key[24];
        u32 vertices;
        int clip;
        render::AnimSource source;
    };
    Entry entries[80];
    size_t count = 0, used = 0;
    u8 data[1600 * 1024];
};

const render::AnimSource* ToonCache::cacheSource(const char* key, u32 vertices, int clip) {
    if (!motion_) return nullptr;
    auto& store = *motion_;
    for (size_t i = 0; i < store.count; ++i) {
        const auto& e = store.entries[i];
        if (e.clip == clip && e.vertices == vertices && !strcmp(e.key, key)) return &e.source;
    }
    if (store.count >= sizeof(store.entries) / sizeof(store.entries[0])) return nullptr;
    char file[72], path[128];
    snprintf(file, sizeof(file), "%.23s_%.31s.tta", key, kToonAnimNames[clip]);
    if (!findFile(file, path, sizeof(path))) return nullptr;
    FILE* f = fopen(path, "rb");
    if (!f) return nullptr;
    setvbuf(f, nullptr, _IONBF, 0);
    const long n = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;
    u8* dest = store.data + store.used;
    const bool ok = n > 0 && size_t(n) <= sizeof(store.data) - store.used &&
                    !fseek(f, 0, SEEK_SET) && fread(dest, 1, size_t(n), f) == size_t(n);
    fclose(f);
    auto& e = store.entries[store.count];
    if (!ok || !e.source.bind(dest, size_t(n), vertices)) return nullptr;
    snprintf(e.key, sizeof(e.key), "%s", key);
    e.clip = clip;
    e.vertices = vertices;
    store.used += size_t(n);
    ++store.count;
    return &e.source;
}

bool ToonCache::init(bool cacheMotion) {
    LightLock_Init(&lock_);
    LightEvent_Init(&wake_, RESET_ONESHOT);
    quit_ = false;
    frame_ = 1;
    for (auto& stream : streams_) for (int p=0;p<3;p++) {
        if (!stream.active[p].reserveWindow(kStreamVertices) || !stream.staging[p].reserveWindow(kStreamVertices)) {
            for(auto& allocated:streams_) for(int i=0;i<3;i++) { allocated.active[i].unload();allocated.staging[i].unload(); }
            streamBytes_=0;return false;
        }
        streamBytes_ += kStreamVertices*32;
    }

    if (cacheMotion) motion_ = new(std::nothrow) MotionStore;
    char path[128];
    if (findFile("clothes.ttx", path, sizeof(path))) {
        clothesFile_ = fopen(path, "rb");
        TtxHeader h;
        bool ok = clothesFile_ && fread(&h, sizeof(h), 1, clothesFile_) == 1 && !memcmp(h.magic, "TTX1", 4) &&
                  h.version == 1;
        if (ok) {
            const u32 entries = h.counts[0] + h.counts[1] + h.counts[2] + h.counts[3];
            memcpy(clothesCounts_, h.counts, sizeof(clothesCounts_));
            numClothesTex_ = h.numTextures;
            clothesMap_ = static_cast<u16*>(malloc(entries * sizeof(u16)));
            clothesEntries_ = static_cast<render::TexEntry*>(malloc(numClothesTex_ * sizeof(render::TexEntry)));
            ok = clothesMap_ && clothesEntries_ && fseek(clothesFile_, h.mapOffset, SEEK_SET) == 0 &&
                 fread(clothesMap_, sizeof(u16), entries, clothesFile_) == entries &&
                 fseek(clothesFile_, h.texOffset, SEEK_SET) == 0 &&
                 fread(clothesEntries_, sizeof(render::TexEntry), numClothesTex_, clothesFile_) == numClothesTex_;
        }
        if (ok) {
            TT_LOG("toon: clothes pack %s (%u textures)", path, numClothesTex_);
        } else {
            TT_LOG("toon: bad clothes pack %s; models keep their own clothing", path);
            if (clothesFile_) fclose(clothesFile_);
            clothesFile_ = nullptr;
            free(clothesMap_);
            free(clothesEntries_);
            clothesMap_ = nullptr;
            clothesEntries_ = nullptr;
            numClothesTex_ = 0;
        }
    } else {
        TT_LOG("toon: no clothes.ttx; models keep their own clothing");
    }

    loadEyes();

    // Main thread runs at 0x30; 0x31 only runs while the main thread waits (vsync, GPU),
    // so loading never takes frame time. Core 0 = the Old 3DS application core.
    loader_ = threadCreate(loaderMain, this, 32 * 1024, 0x31, 0, false);
    if (!loader_) TT_LOG("toon: loader thread failed; parts load synchronously");
    return true;
}

// eyes.ttx: one table of kEyeTexCount textures (bake_toon.EYE_TEXTURES, then 'clear').
void ToonCache::loadEyes() {
    char path[128];
    if (!findFile("eyes.ttx", path, sizeof(path))) {
        TT_LOG("toon: no eyes.ttx; eyes stay open");
        return;
    }
    FILE* f = fopen(path, "rb");
    TtxHeader h;
    u16 map[kEyeTexCount];
    render::TexEntry entries[kEyeTexCount];
    bool ok = f && fread(&h, sizeof(h), 1, f) == 1 && !memcmp(h.magic, "TTX1", 4) && h.version == 1 &&
              h.counts[0] == kEyeTexCount && h.numTextures == kEyeTexCount &&
              fseek(f, h.mapOffset, SEEK_SET) == 0 && fread(map, sizeof(u16), kEyeTexCount, f) == kEyeTexCount &&
              fseek(f, h.texOffset, SEEK_SET) == 0 &&
              fread(entries, sizeof(render::TexEntry), kEyeTexCount, f) == kEyeTexCount;
    int loaded = 0;
    for (; ok && loaded < kEyeTexCount; loaded++) {
        const u32 cost = map[loaded] < kEyeTexCount ? textureCost(entries[map[loaded]]) : 0;
        ok = cost && cost <= kBudgetBytes - streamBytes_ - eyesBytes_ &&
             render::loadTexture(f, entries[map[loaded]], &eyeTex_[loaded]);
        if (ok) eyesBytes_ += cost;
    }
    if (f) fclose(f);
    if (!ok) {
        mem::LinearGuard g;
        for (int i = 0; i < kEyeTexCount; i++) if (eyeTex_[i].data) C3D_TexDelete(&eyeTex_[i]);
        memset(eyeTex_, 0, sizeof(eyeTex_));
        eyesBytes_ = 0;
    }
    eyesLoaded_ = ok;
    TT_LOG("toon: eyes pack %s %s (%lu bytes)", path, ok ? "loaded" : "bad; eyes stay open",
           static_cast<unsigned long>(eyesBytes_));
}

bool ToonCache::initFallback() {
    if (!acquire(defaultToonDna(), ToonLod::High, &fallback_)) return false;
    const u64 t0 = svcGetSystemTick();
    while (!fallback_.ready()) {
        for (const ToonPart* p : {fallback_.legs, fallback_.torso, fallback_.head}) {
            if (p->state == SlotState::Failed) return false;
        }
        if (!loader_) loaderStep();
        svcSleepThread(2 * 1000000LL);
    }
    TT_LOG("toon: default toon ready in %lu ms", static_cast<unsigned long>(msSince(t0)));
    return true;
}

void ToonCache::shutdown() {
    if (loader_) {
        quit_ = true;
        LightEvent_Signal(&wake_);
        const bool joined = ::tt::gpu::joinBounded(loader_, "toon loader", 2000ULL * 1000 * 1000);
        loader_ = nullptr;
        if (!joined) return; // still loading a part: leave its memory to the process exit
    }
    ::tt::gpu::frameSync();
    for (auto& stream : streams_) for (int p=0;p<3;p++) {
        if(stream.files[p]) { fclose(stream.files[p]);stream.files[p]=nullptr; }
        stream.active[p].unload(); stream.staging[p].unload();
    }
    streamBytes_ = 0;
    for (ToonPart& p : parts_) {
        p.model.unload();
        p.neutral.unload();
        for (auto& source : p.motion) source = nullptr;
        p.key[0] = '\0';
        p.refs = 0;
        p.pinned = false;
        p.retiredFrame = 0;
        p.bytes = 0;
        p.state = SlotState::Free;
    }
    delete motion_;
    motion_ = nullptr;
    for (ToonClothing& c : clothes_) {
        // A queued replacement can still own the previous texture.
        if (c.tex.data) {
            mem::LinearGuard g;
            C3D_TexDelete(&c.tex);
        }
        c = ToonClothing{};
    }
    fallback_ = ToonLook{};
    if (eyesLoaded_) {
        mem::LinearGuard g;
        for (C3D_Tex& t : eyeTex_) C3D_TexDelete(&t);
    }
    memset(eyeTex_, 0, sizeof(eyeTex_));
    eyesLoaded_ = false;
    eyesBytes_ = 0;
    if (clothesFile_) fclose(clothesFile_);
    clothesFile_ = nullptr;
    free(clothesMap_);
    free(clothesEntries_);
    clothesMap_ = nullptr;
    clothesEntries_ = nullptr;
}

u32 ToonCache::linearBytes() const {
    Lock lock(lock_);
    u32 total = streamBytes_ + eyesBytes_;
    for (const auto& p : parts_) total += p.bytes;
    for (const auto& c : clothes_) total += c.bytes;
    return total;
}

int ToonCache::partsLoaded() const {
    int n = 0;
    for (const ToonPart& p : parts_) n += p.state == SlotState::Ready;
    return n;
}

int ToonCache::pendingLoads() const {
    int n = 0;
    for (const ToonPart& p : parts_) n += p.state == SlotState::Queued;
    for (const ToonClothing& c : clothes_) n += c.state == SlotState::Queued;
    return n;
}

// ---- main thread: booking ----

ToonPart* ToonCache::bookPart(const char* key, bool animated) {
    Lock l(lock_);
    clock_++;
    for (ToonPart& p : parts_) {
        if (p.state != SlotState::Free && !strcmp(p.key, key)) {
            if (p.state == SlotState::Failed) return nullptr;
            p.refs++;
            p.lastUsed = clock_;
            return &p;
        }
    }
    // A free slot, else recycle the least recently used unreferenced one (the loader
    // frees its old data before loading the new part into it).
    ToonPart* slot = nullptr;
    for (ToonPart& p : parts_) {
        if (p.state == SlotState::Free) {
            slot = &p;
            break;
        }
    }
    if (!slot) {
        for (ToonPart& p : parts_) {
            if (p.refs || p.pinned || p.retiredFrame >= frame_ || p.state == SlotState::Queued) continue;
            if (!slot || clock_ - p.lastUsed > clock_ - slot->lastUsed) slot = &p;
        }
    }
    if (!slot) {
        TT_LOG("toon: part table full (%d)", kMaxParts);
        return nullptr;
    }
    snprintf(slot->key, sizeof(slot->key), "%s", key);
    slot->refs = 1;
    slot->lastUsed = clock_;
    slot->animated = animated;
    __sync_synchronize();
    slot->state = SlotState::Queued;
    LightEvent_Signal(&wake_);
    return slot;
}

ToonClothing* ToonCache::bookClothing(u8 table, u8 index) {
    if (!clothesFile_ || table >= 4 || !clothesCounts_[table]) return nullptr;
    u32 base = 0;
    for (u8 t = 0; t < table; t++) base += clothesCounts_[t];
    if (index >= clothesCounts_[table]) index = 0; // upstream falls back to entry 0
    u16 texIndex = clothesMap_[base + index];
    if (texIndex == 0xFFFF) texIndex = clothesMap_[base]; // not in this (boot) pack
    if (texIndex == 0xFFFF || texIndex >= numClothesTex_) return nullptr;

    Lock l(lock_);
    clock_++;
    ToonClothing* slot = nullptr;
    for (ToonClothing& c : clothes_) {
        if (c.state != SlotState::Free && c.texIndex == texIndex) {
            if (c.state == SlotState::Failed) return nullptr;
            c.refs++;
            c.lastUsed = clock_;
            return &c;
        }
        if (c.state == SlotState::Free && !slot) slot = &c;
    }
    if (!slot) {
        for (ToonClothing& c : clothes_) {
            if (c.refs || c.pinned || c.retiredFrame >= frame_ || c.state == SlotState::Queued) continue;
            if (!slot || clock_ - c.lastUsed > clock_ - slot->lastUsed) slot = &c;
        }
    }
    if (!slot) return nullptr;
    slot->texIndex = texIndex;
    slot->refs = 1;
    slot->lastUsed = clock_;
    __sync_synchronize();
    slot->state = SlotState::Queued;
    LightEvent_Signal(&wake_);
    return slot;
}

void ToonCache::pin(const ToonLook* look) {
    Lock l(lock_);
    for (ToonPart& p : parts_) p.pinned = false;
    for (ToonClothing& c : clothes_) c.pinned = false;
    if (!look) return;
    for (ToonPart* p : {look->legs, look->torso, look->head, look->lashes}) {
        if (p) p->pinned = true;
    }
    for (ToonClothing* c : look->clothes) {
        if (c) c->pinned = true;
    }
}

void ToonCache::release(ToonLook* look) {
    Lock l(lock_);
    for (ToonPart* p : {look->legs, look->torso, look->head, look->lashes}) {
        if (p && p->refs > 0 && --p->refs==0) p->retiredFrame=frame_;
    }
    for (ToonClothing* c : look->clothes) {
        if (c && c->refs > 0 && --c->refs==0) c->retiredFrame=frame_;
    }
    *look = ToonLook{};
}

bool ToonCache::acquire(const ToonDna& dna, ToonLod lod, ToonLook* out) {
    ToonLook next;
    next.cache = this;
    ToonPartCodes codes;
    partCodes(dna, &codes);
    const char* lodName = lod == ToonLod::High ? "500" : "250";
    char key[24];
    snprintf(key, sizeof(key), "legs_%s_%s", codes.legs, lodName);
    next.legs = bookPart(key, true);
    snprintf(key, sizeof(key), "torso_%s_%s", codes.torso, lodName);
    next.torso = bookPart(key, true);
    snprintf(key, sizeof(key), "head_%s_%s", codes.head, lodName);
    next.head = bookPart(key, codes.headAnimated);
    if (codes.hasLashes) {
        snprintf(key, sizeof(key), "lashes_%s", codes.lashes);
        next.lashes = bookPart(key, false); // optional
    }
    if (!next.valid()) {
        release(&next);
        return false;
    }
    float tints[kDnaTintCount][4];
    tintColors(dna, tints);
    static_assert(kDnaTintCount == render::kTintCount, "tint slot count");
    memcpy(next.tints.rgba, tints, sizeof(tints));
    ClothingTex cloth[kTexSlotCount];
    clothingTextures(dna, cloth);
    for (int s = 1; s < kTexSlotCount; s++) next.clothes[s] = bookClothing(cloth[s].table, cloth[s].index);
    next.scale = bodyScale(dna);
    next.nametagHeight = toonHeight(dna) + 0.5f;
    release(out);
    *out = next;
    if (!loader_) {
        while (loaderStep()) {
        }
    }
    return true;
}

// ---- loader thread: all linear-memory work ----

void ToonCache::loaderMain(void* arg) {
    tt::crash::installForThisThread(); // a fault here shows the crash screen, not a silent exit
    ToonCache& self = *static_cast<ToonCache*>(arg);
    while (!self.quit_) {
        if (!self.loaderStep()) LightEvent_Wait(&self.wake_);
    }
}

bool ToonCache::loaderStep() {
    // A busy street can keep the part and clothing queues nonempty for seconds.
    if (streamStep(true)) return true;
    ToonPart* part = nullptr;
    ToonClothing* cloth = nullptr;
    {
    Lock lock(lock_);
    for (ToonPart& p : parts_) {
        if (p.state == SlotState::Queued && p.retiredFrame < frame_) {
            part = &p;
            break;
        }
    }
    if (!part) {
        for (ToonClothing& c : clothes_) {
            if (c.state == SlotState::Queued && c.retiredFrame < frame_) {
                cloth = &c;
                break;
            }
        }
    }
    }
    if (!part && !cloth) return streamStep();
    if (part) loadPart(*part);
    if (cloth) loadClothing(*cloth);
    return true;
}

bool ToonCache::admit(u32 bytes) {
    if (bytes > kBudgetBytes) return false;
    while (linearBytes() > kBudgetBytes - bytes) {
        ToonPart* victim = nullptr;
        ToonClothing* cloth = nullptr;
        {
            Lock lock(lock_);
            u32 retained = streamBytes_ + eyesBytes_;
            u32 oldest = 0;
            // Both tables use the same booking clock. Include protected and
            // queued bytes before discarding anything for an impossible load.
            auto eligible = [&](const auto& item) {
                if (item.state != SlotState::Ready || item.refs || item.pinned || item.retiredFrame >= frame_) {
                    retained += item.bytes;
                    return false;
                }
                const u32 age = clock_ - item.lastUsed;
                if (!item.bytes || ((victim || cloth) && age <= oldest)) return false;
                oldest = age;
                return true;
            };
            for (auto& p : parts_) if (eligible(p)) victim = &p;
            for (auto& c : clothes_) if (eligible(c)) cloth = &c;
            if (retained > kBudgetBytes - bytes || (!victim && !cloth)) return false;
            if (cloth) {
                cloth->state = SlotState::Free;
            } else {
                victim->state = SlotState::Free;
                victim->key[0] = 0;
            }
        }
        if (cloth) {
            {
                mem::LinearGuard guard;
                C3D_TexDelete(&cloth->tex);
                cloth->tex = {};
            }
            Lock lock(lock_);
            cloth->bytes = 0;
        } else {
            victim->model.unload();
            victim->neutral.unload();
            Lock lock(lock_);
            victim->bytes = 0;
        }
    }
    return true;
}

namespace {
u32 alignLinear(u32 bytes) { return (bytes+127)&~127u; }
u32 textureCost(const render::TexEntry& entry) {
    if (entry.width<8 || entry.height<8 || entry.width>256 || entry.height>256 ||
        (entry.width&(entry.width-1)) || (entry.height&(entry.height-1)) ||
        !entry.mipLevels || entry.mipLevels>6 || entry.format>13) return 0;
    const u32 bits[14]={32,24,16,16,16,16,16,8,8,8,4,4,4,8};
    u32 expected=0,w=entry.width,hgt=entry.height;
    for(u32 m=0;m<entry.mipLevels;m++) {
        if(w<8 || hgt<8) return 0;
        expected+=w*hgt*bits[entry.format]/8;w/=2;hgt/=2;
    }
    return entry.dataSize==expected?alignLinear(expected):0;
}
// Preflight the exact baked buffer sizes, including every mip, before allocating.
u32 partCost(const char* path,bool animated) {
    FILE* f=fopen(path,"rb");
    u8 h[64];
    if (!f || fread(h,1,64,f)!=64 || memcmp(h,"TTM1",4)) { if (f) fclose(f); return 0; }
    u16 textures=0; u32 nv=0,ni=0,table=0;
    memcpy(&textures,h+8,2); memcpy(&nv,h+12,4); memcpy(&ni,h+16,4); memcpy(&table,h+44,4);
    if (!nv || nv>512 || ni>65535 || textures>64 || fseek(f,table,SEEK_SET)) { fclose(f); return 0; }
    u32 cost=alignLinear(nv*16)+alignLinear(ni*2)+(animated?alignLinear(nv*16):0);
    for (u16 i=0;i<textures;i++) {
        render::TexEntry entry{};
        if (fread(&entry,sizeof(entry),1,f)!=1 || entry.dataSize>ToonCache::kBudgetBytes) { fclose(f); return 0; }
        if (!textureCost(entry)) { fclose(f);return 0; }
        cost+=alignLinear(entry.dataSize);
    }
    fclose(f); return cost;
}
}

void ToonCache::loadPart(ToonPart& p) {
    const u64 t0 = svcGetSystemTick();
    // Recycled slot: free whatever it held before.
    p.model.unload();
    p.neutral.unload();
    char key[sizeof(p.key)];
    {
        Lock l(lock_);
        memcpy(key, p.key, sizeof(key));
    }
    char file[48], path[128];
    snprintf(file, sizeof(file), "%s.ttm", key);
    { Lock lock(lock_); p.bytes=0; }
    bool ok = findFile(file,path,sizeof(path));
    const u32 cost=ok?partCost(path,p.animated):0;
    const bool denied = cost && !admit(cost);
    ok = cost && !denied && p.model.load(path);
    for (auto& source : p.motion) source = nullptr;
    if (ok && p.animated) {
        const u32 vertices = p.model.numVertices();
        ok = p.neutral.reserveWindow(vertices);
        if (ok) {
            p.motion[kAnimNeutral] = cacheSource(key, vertices, kAnimNeutral);
            if (p.motion[kAnimNeutral]) {
                ok = p.neutral.readMemory(*p.motion[kAnimNeutral], 0, false);
            } else {
                snprintf(file,sizeof(file),"%s_neutral.tta",key);
                FILE* f=findFile(file,path,sizeof(path))?fopen(path,"rb"):nullptr;
                ok=p.neutral.readWindow(f,0,false,vertices);
                if (f) fclose(f);
            }
        }
        if (ok) {
            p.motion[kAnimWalk] = cacheSource(key, vertices, kAnimWalk);
            p.motion[kAnimRun] = cacheSource(key, vertices, kAnimRun);
        }
    }
    if (!ok) { p.model.unload(); p.neutral.unload(); }
    const u32 bytes=ok?cost:0;
    {
        Lock lock(lock_);
        p.bytes = bytes;
        // Existing holders keep their fallback. Allow a later booking to
        // retry budget pressure without retrying missing files every frame.
        if (denied) p.key[0] = 0;
        __sync_synchronize();
        p.state = ok ? SlotState::Ready : SlotState::Failed;
    }
    if (ok) {
        TT_LOG("toon: loaded %s in %lu ms (%lu KB)", key, static_cast<unsigned long>(msSince(t0)),
               static_cast<unsigned long>(bytes / 1024));
    } else {
        TT_LOG("toon: %s part %s", denied ? "budget denied" : "missing", key);
    }
}

void ToonCache::loadClothing(ToonClothing& c) {
    if (c.tex.data) {
        mem::LinearGuard g;
        C3D_TexDelete(&c.tex); // recycled slot
    }
    c.tex = C3D_Tex{};
    { Lock lock(lock_); c.bytes=0; }
    const u32 cost=textureCost(clothesEntries_[c.texIndex]);
    const bool denied = cost && !admit(cost);
    const bool ok = cost && !denied && render::loadTexture(clothesFile_, clothesEntries_[c.texIndex], &c.tex);
    Lock lock(lock_);
    c.bytes = ok ? cost : 0;
    if (denied) c.texIndex = 0xFFFF;
    __sync_synchronize();
    c.state = ok ? SlotState::Ready : SlotState::Failed;
}

void ToonCache::pump() {
    // The caller's C3D_FrameBegin(SYNCDRAW) fenced the previous frame's GPU work: all frees,
    // recycling and staging publication follow it.
    {
    Lock lock(lock_);
    ++frame_;
    peersFull_=false;
    for (auto& s : streams_) if (s.state==StreamState::Staged) {
        if (s.loadedGeneration==s.generation) {
            for (int p=0;p<3;p++) { s.active[p].swap(s.staging[p]); s.activeFallback[p]=s.stagedFallback[p]; }
            s.valid=true;
            s.holdingStride=false;
            render::Anim::WindowQuery query(s.time,s.loop);
            for (int p=0;p<3;++p) {
                s.shownBlend[p]=0;
                s.active[p].windowMatches(query,&s.shownBlend[p]);
            }
            s.state=StreamState::Idle;
        } else s.state=s.owner?StreamState::Queued:StreamState::Idle;
    }
    LightEvent_Signal(&wake_);
    }
    if(!loader_) while(loaderStep()) {}
}

void ToonCache::forget(const void* owner) {
    Lock lock(lock_);
    for (auto& s : streams_) if (s.owner==owner) {
        peersFull_=false;
        s.owner=nullptr; ++s.generation; s.valid=false; s.holdingStride=false;
        if(s.state!=StreamState::Loading) s.state=StreamState::Idle;
    }
}

bool ToonCache::sample(const void* owner,const ToonLook& look,int clip,float time,bool loop,Pose* pose) {
    if (!owner || clip<0 || clip>=kToonAnimCount) return false;
    Lock lock(lock_);
    // Reuse an already published sample for equal part keys and source frames.
    // Publication/reuse is fenced by pump(), so another owner cannot overwrite it
    // during this GPU frame. Different blends can still share the same two keys.
    const ToonPart* parts[3]={look.legs,look.torso,look.head};
    render::Anim::WindowQuery query(time,loop);
    // A clip indexes possible shares, never eligibility. Visit in the
    // original stream order and check queued, stale and forgotten slots.
    const bool local=owner==localOwner_;
    for (unsigned mask=clipSlots_[clip];mask;mask&=mask-1) {
        auto& shared=streams_[__builtin_ctz(mask)];
        if (!shared.valid || shared.clip!=clip) continue;
        if (local && shared.owner!=owner) continue;
        if (shared.owner==localOwner_ && !local) continue;
        // Let a moving owner refresh its own pair before a trailing peer
        // can pin last frame's pair. Already drawn poses can still be shared.
        if (motion_ && clip<=kAnimRun && shared.owner!=owner && shared.usedFrame!=frame_) continue;
        // Keep this caller's interpolation while checking the three parts. Only
        // publish it after a full match, so a miss cannot leave a partial pose.
        float blend[3] = {};
        bool match=true;
        for(int p=0;p<3 && match;p++) {
            match=!strcmp(shared.key[p],parts[p]->key);
            if (shared.activeFallback[p] && (clip==kAnimWalk || clip==kAnimRun) &&
                frame_>=shared.retryFrame) match=false;
            if(shared.animated[p] && !shared.activeFallback[p])
                match=match && shared.active[p].windowMatches(query,&blend[p]);
        }
        if(!match) continue;
        shared.usedFrame=frame_;
        for(int p=0;p<3;p++) {
            pose->parts[p]=shared.activeFallback[p] ? &parts[p]->neutral :
                           shared.active[p].loaded()?&shared.active[p]:nullptr;
            pose->blend[p]=blend[p];
            if (shared.owner==owner) shared.shownBlend[p]=blend[p];
        }
        return true;
    }
    Stream* slot=local ? &streams_[0] : nullptr;
    for (auto& s : streams_) if (s.owner==owner) { slot=&s; break; }
    if (!slot) {
        // Only pump() publishes staged windows or advances the reuse
        // fence. Between pumps, only forget() can free another peer slot.
        if (peersFull_) return false;
        for (auto& s : streams_) if (&s!=&streams_[0] && s.state==StreamState::Idle &&
            (!s.owner || s.usedFrame+2<frame_) && (!slot || s.usedFrame<slot->usedFrame)) slot=&s;
        if (!slot) {
            // Keep the original scan near the reuse fence's u32 wrap.
            peersFull_=(frame_+2>=frame_);
            return false;
        }
    }
    auto& s=*slot;
    bool sameLook=s.owner==owner;
    for (int p=0;p<3;p++) sameLook=sameLook && !strcmp(s.key[p],parts[p]->key);
    const bool changed=!sameLook || s.clip!=clip;
    if (changed) {
        // A gait switch still needs a new window, but dropping to neutral
        // while it streams makes a moving Toon appear to slide. Draw the
        // published stride at its old time until the new generation arrives.
        const auto stride=[](int id) { return id==kAnimWalk || id==kAnimRun; };
        s.holdingStride=local && sameLook && stride(clip) && stride(s.clip) &&
                        (s.valid || s.holdingStride);
        const u16 bit=1u<<(slot-streams_);
        clipSlots_[s.clip]&=~bit;
        clipSlots_[clip]|=bit;
        ++s.generation; s.valid=false; s.owner=owner; s.clip=clip; s.time=time; s.loop=loop;
        for (int p=0;p<3;p++) { snprintf(s.key[p],sizeof(s.key[p]),"%s",parts[p]->key); s.vertices[p]=parts[p]->model.numVertices(); s.animated[p]=parts[p]->animated; }
    }
    // A command for a peer or the first stereo eye may already point at
    // this window. Never rotate it twice within a submission.
    const bool writable = s.usedFrame != frame_ && s.state == StreamState::Idle;
    s.usedFrame=frame_;
    // This owner's valid, unchanged matching pair would have returned
    // in the share scan above. Avoid repeating the sampling math on a miss.
    bool matches=false;
    if (writable && clip <= kAnimRun && motion_) {
        // All three parts must be available. A missing clip uses the
        // ordinary streaming and retry path, including neutral attachments.
        bool ready = true;
        for (int p=0;p<3;++p)
            if (s.animated[p] && !parts[p]->motion[clip]) ready=false;
        for (int p=0;p<3 && ready;++p) {
            s.staging[p].clearWindow();
            if (s.animated[p]) {
                ready=s.staging[p].readMemory(*parts[p]->motion[clip],query,
                                              toonDuration(static_cast<ToonAnim>(clip),s.key[p]));
            }
        }
        if (ready) {
            for (int p=0;p<3;++p) {
                s.active[p].swap(s.staging[p]);
                s.activeFallback[p]=false;
            }
            s.valid=matches=true;
            s.holdingStride=false;
        }
    }
    if (!matches) {
        if (s.state==StreamState::Idle) { s.time=time; s.loop=loop; s.state=StreamState::Queued; LightEvent_Signal(&wake_); }
    }
    if (!s.valid && !s.holdingStride) return false;
    for (int p=0;p<3;p++) {
        pose->parts[p]=s.activeFallback[p] ? &parts[p]->neutral :
                       s.active[p].loaded()?&s.active[p]:nullptr;
        // Do not rewind to the time at which the loader first requested
        // this pair. Advance to the shared edge, or hold the last drawn pose.
        if (!s.holdingStride && !s.activeFallback[p])
            s.active[p].windowBlend(query,&s.shownBlend[p]);
        pose->blend[p]=s.activeFallback[p] ? 0 : s.shownBlend[p];
    }
    return true;
}

bool ToonCache::streamStep(bool localOnly) {
    Stream* slot=nullptr;
    char keys[3][24]; u32 vertices[3]; bool animated[3], keepNeutral[3];
    float time=0; bool loop=false; int clip=0; u32 generation=0;
    {
        Lock lock(lock_);
        if (localOnly && streams_[0].state!=StreamState::Queued) return false;
        for (auto& s : streams_) if (s.state==StreamState::Queued) { slot=&s; break; }
        if (!slot) return false;
        slot->state=StreamState::Loading;
        memcpy(keys,slot->key,sizeof(keys)); memcpy(vertices,slot->vertices,sizeof(vertices));
        memcpy(animated,slot->animated,sizeof(animated));
        time=slot->time; loop=slot->loop; clip=slot->clip; generation=slot->generation;
        for (int p=0;p<3;p++) {
            const bool retry=(clip==kAnimWalk || clip==kAnimRun) && frame_>=slot->retryFrame;
            keepNeutral[p]=slot->valid && slot->activeFallback[p] && !retry;
        }
        if (!slot->valid || frame_>=slot->retryFrame) slot->retryFrame=frame_+30;
    }
    bool fallback[3]={};
    for (int p=0;p<3;p++) {
        slot->staging[p].clearWindow();
        if (!animated[p]) continue;
        if (keepNeutral[p]) { fallback[p]=true; continue; }
        char file[72],path[160];
        snprintf(file,sizeof(file),"%.23s_%.31s.tta",keys[p],kToonAnimNames[clip]);
        if(strcmp(file,slot->fileNames[p])) {
            if(slot->files[p]) fclose(slot->files[p]);
            snprintf(slot->fileNames[p],sizeof(slot->fileNames[p]),"%s",file);
            slot->files[p]=findFile(file,path,sizeof(path))?fopen(path,"rb"):nullptr;
        }
        bool ok=slot->staging[p].readWindow(slot->files[p],time,loop,vertices[p],
            toonDuration(static_cast<ToonAnim>(clip),keys[p]));
        if (!ok) {
            // ToonAvatar already has a resident neutral window. Do not cache its
            // file handle under the requested walk/run name after an I/O error.
            fallback[p]=true;
            TT_LOG("toon: clip %s %s, using neutral", file, slot->files[p] ? "read failed" : "missing");
            if(slot->files[p]) fclose(slot->files[p]);
            slot->files[p]=nullptr;
            slot->fileNames[p][0]='\0';
        }
    }
    { Lock lock(lock_); memcpy(slot->stagedFallback,fallback,sizeof(fallback)); slot->loadedGeneration=generation; slot->state=StreamState::Staged; }
    return true;
}

} // namespace tt::world
