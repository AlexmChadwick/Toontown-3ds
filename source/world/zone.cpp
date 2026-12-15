#include "world/zone.h"

#include "core/crash.h"
#include "core/load_profile.h"
#include "core/log.h"
#include "render/quality.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#ifdef __3DS__
#include "core/gpu_sync.h"
#include "render/renderer.h"
#include "world/asset_loader.h"
#endif

namespace tt::world {
namespace {
struct Header {
    char magic[4];
    uint16_t version, flags;
    uint32_t branch, chunks, vis, floors, triggers;
    uint32_t chunkOff, visOff, floorOff, triggerOff, collisionOff, collisionSize, size;
    uint32_t poolOff, poolSize; // v3 shared texture pool (zero and reserved in v1/v2)
};
struct Chunk {
    uint32_t zone, firstVis, numVis, offset, size, geom, tex, draws, tris;
    float min[3], max[3];
    uint32_t firstFloor, numFloors;
    char name[12];
    uint32_t lowOffset, lowSize, lowGeom, lowTex, lowDraws, lowTris;
};
struct Floor { float p[9]; uint16_t cell, zone; };
static_assert(sizeof(Header) == 64 && sizeof(Chunk) == 104 && sizeof(Floor) == 40, "TZ layout");
static_assert(sizeof(Zone::Trigger) == 156, "TZ trigger layout");
bool span(uint32_t off, uint32_t count, uint32_t stride, uint32_t size) {
    return off >= 64 && off <= size && count <= (size - off) / stride;
}
bool section(uint32_t off, uint32_t count, uint32_t stride, uint32_t size) {
    return off % 128 == 0 && span(off, count, stride, size);
}
uint32_t gReadCount = 0; // Zone::load open timing (one main-thread caller)
bool readAt(FILE* f, uint32_t off, void* dst, size_t bytes) {
    ++gReadCount;
    return fseek(f, static_cast<long>(off), SEEK_SET) == 0 && fread(dst, 1, bytes, f) == bytes;
}
// What a TZ already opened this session needs on reopen. Checking the model headers is
// one small SD read per chunk mesh (about 1.4 ms each in Old Azahar, 100 ms for 2200.tz),
// and the vis / floor / trigger / collision block at the front of the file is 245 to 500 KB
// (the collision read alone was 40 to 58 ms). Both only depend on the file's bytes. The key
// hashes the path, the header and the whole chunk table (every blob offset, size and
// budget), which are read on each open anyway; structural checks still run every time and
// collision is parsed again from the kept block. Up to four files keep their model results,
// the two most recently opened also keep their block (at most 2 MiB of heap).
// modelsKnown: the mesh checks finished with every mesh valid (on the device they run on
// the zone loader thread after load() returns, so an entry may hold only the block).
struct ValidEntry {
    uint64_t key; uint32_t chunks; uint32_t used;
    uint64_t pathKey; // fnv64 of the path alone (Zone::prefetch skips a kept block)
    uint8_t* block; uint32_t blockEnd;
    bool modelsKnown;
    bool letters[Zone::kMaxChunks]; uint16_t batches[Zone::kMaxChunks];
};
constexpr int kValidEntries = 4;
constexpr int kKeptBlocks = 2;
constexpr uint32_t kMetaBlockCap = 1024u * 1024u;
ValidEntry gValid[kValidEntries];
uint32_t gValidUse = 0;
uint64_t fnv64(uint64_t h, const void* data, size_t bytes) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < bytes; ++i) h = (h ^ p[i]) * 1099511628211ull;
    return h;
}
#ifdef __3DS__
// The front block of a TZ: chunk table, vis, floors, triggers and collision. 0 when the header
// is not a TZ or the block would pass the cap (load() checks every section again).
uint32_t frontEnd(const Header& h, uint64_t fileSize) {
    if (memcmp(h.magic,"TZ01",4) || h.version<1 || h.version>3 || h.chunks>Zone::kMaxChunks) return 0;
    const uint64_t stride=h.version>=2 ? 104 : 80;
    const uint64_t ends[]={h.chunkOff+h.chunks*stride, h.visOff+uint64_t(h.vis)*2, h.floorOff+uint64_t(h.floors)*40,
                           h.triggerOff+uint64_t(h.triggers)*156, uint64_t(h.collisionOff)+h.collisionSize};
    uint64_t end=0;
    for (uint64_t e:ends) end=std::max(end,e);
    return end<=fileSize && end<=kMetaBlockCap ? static_cast<uint32_t>(end) : 0;
}
// Zone::prefetch: one front block read ahead on the shared AssetLoader (main thread only).
struct FrontAhead {
    char path[128];
    LoadTicket ticket;
};
FrontAhead gFront{};
uint32_t frontSizer(const uint8_t* head, uint32_t fileSize) {
    Header h;
    memcpy(&h, head, sizeof(h));
    return frontEnd(h, fileSize);
}
// A file whose block is kept from an earlier open needs only the header and chunk table.
uint32_t tableSizer(const uint8_t* head, uint32_t fileSize) {
    Header h;
    memcpy(&h, head, sizeof(h));
    if (memcmp(h.magic,"TZ01",4) || h.version<1 || h.version>3 || h.chunks>Zone::kMaxChunks) return 0;
    const uint64_t end=h.chunkOff+uint64_t(h.chunks)*(h.version>=2 ? 104 : 80);
    return end<=fileSize ? static_cast<uint32_t>(end) : 0;
}
// The read-ahead front of `path` (waiting up to 500 ms for a read in flight); false when it was
// not asked for, is absent or failed. Drops any other read-ahead.
bool takeFront(const char* path, uint8_t*& data, uint32_t& size, uint32_t& fileSize) {
    data=nullptr; size=0; fileSize=0;
    if (gFront.ticket==kNoTicket) return false;
    bool ok=false;
    uint32_t waited=0;
    if (!strcmp(gFront.path,path)) {
        LoadStatus st=AssetLoader::poll(gFront.ticket);
        for (;st==LoadStatus::Pending && waited<500;waited+=2) {
            svcSleepThread(2000000LL);
            st=AssetLoader::poll(gFront.ticket);
        }
        ok=st==LoadStatus::Ready && AssetLoader::takeHead(gFront.ticket,data,size,fileSize);
        if (ok) gFront.ticket=kNoTicket;
        if (ok && !data) ok=false; // absent: load() fails on its own open as before
        TT_LOG("zone open: front %s (%lu KB)%s", ok ? "read ahead" : "not ready",
               static_cast<unsigned long>(size/1024), waited ? " after a wait" : "");
    }
    if (gFront.ticket!=kNoTicket) AssetLoader::cancel(gFront.ticket);
    gFront=FrontAhead{};
    return ok;
}
#endif
bool bounds(const float* lo, const float* hi) {
    for (int i = 0; i < 3; ++i)
        if (!std::isfinite(lo[i]) || !std::isfinite(hi[i]) || lo[i] > hi[i]) return false;
    return true;
}
Chunk modelInfo(const Chunk& chunk, uint8_t lod) {
    Chunk c=chunk;
    if (lod==1) {
        c.offset=c.lowOffset; c.size=c.lowSize; c.geom=c.lowGeom;
        c.tex=c.lowTex; c.draws=c.lowDraws; c.tris=c.lowTris;
    }
    return c;
}
float distance2(const Vec3& p, const Chunk& c) {
    const float v[3]={p.x,p.y,p.z};
    float result=0;
    for (int a=0;a<3;++a) {
        const float d=std::max(std::max(c.min[a]-v[a],v[a]-c.max[a]),0.0f);
        result+=d*d;
    }
    return result;
}
// Validate every field trusted by Model::load before permitting GPU allocation. In v3 a
// texture's data may live in the zone's shared pool instead of the blob: its blob-relative
// offset then wraps (u32) to the pool, exactly as Model::loadFrom rebases it.
// DNA sign letters are decals on MickeyFont's palette. The name is baked into the
// TTM; the sign bit itself is not. Window decals use other textures.
bool signFontName(const char* name) {
    return std::strstr(name, "palette_2tmlc") != nullptr;
}
bool validModel(FILE* f, const Chunk& c, uint32_t poolOff, uint32_t poolSize, bool* letters,
                uint16_t* letterBatches) {
    struct ModelHeader {
        char magic[4]; uint16_t version, flags, textures, batches;
        uint32_t vertices, indices; float scale[3], offset[3];
        uint32_t texOff, batchOff, vertexOff, indexOff, reserved;
    } h;
    static_assert(sizeof(h) == 64, "TTM header");
    // Header and record tables sit at the front of every baked TTM (at most 1480 bytes in
    // the current SD set), so one exact read of this prefix replaces a read per table.
    uint8_t prefix[1536];
    const uint32_t have=std::min<uint32_t>(c.size,sizeof(prefix));
    if (c.size >= 64 && readAt(f, c.offset, prefix, have)) std::memcpy(&h, prefix, sizeof(h));
    else return false;
    auto records=[&](uint32_t off, void* dst, uint32_t bytes) {
        if (off<=have && bytes<=have-off) { std::memcpy(dst, prefix+off, bytes); return true; }
        return readAt(f, c.offset+off, dst, bytes);
    };
    if (memcmp(h.magic,"TTM1",4) ||
        h.version != 1 || (h.flags & ~uint16_t{1}) || h.batches != c.draws || h.indices % 3 || h.indices / 3 != c.tris ||
        static_cast<uint64_t>(h.vertices)*16 + static_cast<uint64_t>(h.indices)*2 != c.geom) return false;
    for (int i=0;i<3;++i)
        if (!std::isfinite(h.scale[i]) || h.scale[i]<=0 || !std::isfinite(h.offset[i])) return false;
    if (!span(h.texOff,h.textures,48,c.size) || !span(h.batchOff,h.batches,24,c.size) ||
        !span(h.vertexOff,h.vertices,16,c.size) || !span(h.indexOff,h.indices,2,c.size)) return false;
    struct Tex { uint16_t w, h; uint8_t fmt, mips, ws, wt; uint32_t off, size; char name[32]; };
    uint64_t total=0;
    // Records are read 16 at a time: one seek + read each was an SD round trip per record.
    static_assert(sizeof(Tex) == 48, "TTM texture record");
    bool fontTex[256]={};
    Tex texBlock[16];
    for (uint32_t i=0;i<h.textures;++i) {
        if (i%16==0 && !records(h.texOff+i*48,texBlock,std::min<uint32_t>(16,h.textures-i)*48)) return false;
        const Tex& t=texBlock[i%16];
        if (i<256) {
            char name[33];
            std::memcpy(name, t.name, 32);
            name[32]=0;
            fontTex[i]=signFontName(name);
        }
        if (t.w<8 || t.h<8 || t.w>512 || t.h>512 ||
            (t.w & (t.w-1)) || (t.h & (t.h-1)) || !t.mips || t.mips>6 ||
            (t.ws!=0 && t.ws!=2) || (t.wt!=0 && t.wt!=2)) return false;
        const uint32_t at=c.offset+t.off;
        const bool pooled=poolSize && at>=poolOff && t.size<=poolSize && at-poolOff<=poolSize-t.size;
        if (!pooled && !span(t.off,t.size,1,c.size)) return false;
        uint32_t bpp=0;
        switch(t.fmt) {
            case 0: bpp=32; break;
            case 2: case 3: case 4: case 5: bpp=16; break;
            case 7: case 8: case 9: case 13: bpp=8; break;
            case 12: bpp=4; break;
            default: return false;
        }
        uint32_t expected=0;
        for (uint32_t m=0;m<t.mips;++m) {
            if ((t.w>>m)<8 || (t.h>>m)<8) return false;
            expected+=(t.w>>m)*(t.h>>m)*bpp/8;
        }
        if (expected!=t.size) return false;
        total+=t.size;
    }
    if (total!=c.tex) return false;
    struct Batch { uint16_t texture; uint8_t blend,flags,tint,layer,slot,pad; uint32_t fv,nv,fi,ni; };
    uint16_t ids[512];
    static_assert(sizeof(Batch) == 24, "TTM batch record");
    Batch batchBlock[16];
    for (uint32_t i=0;i<h.batches;++i) {
        if (i%16==0 && !records(h.batchOff+i*24,batchBlock,std::min<uint32_t>(16,h.batches-i)*24)) return false;
        const Batch& b=batchBlock[i%16];
        if ((b.texture!=65535 && b.texture>=h.textures) || b.blend>2 || b.flags>3 || b.tint ||
            b.layer>4 || b.slot || b.pad || b.fv>h.vertices || b.nv>h.vertices-b.fv ||
            b.fi>h.indices || b.ni>h.indices-b.fi || b.ni%3) return false;
        if (b.layer && b.texture<256 && fontTex[b.texture]) {
            if (letters) *letters=true;
            if (letterBatches && *letterBatches<65535) ++*letterBatches;
        }
        // Model::loadFrom checks indices in memory; only scan here when it cannot.
        // Header flags bit0: indices are already absolute (baked that way).
        const bool absolute = (h.flags & 1) != 0;
        for (uint32_t j=0;h.vertices>0x10000 && j<b.ni;) {
            const uint32_t n=std::min(b.ni-j,static_cast<uint32_t>(512));
            if (!readAt(f,c.offset+h.indexOff+(b.fi+j)*2,ids,n*2)) return false;
            for (uint32_t k=0;k<n;++k) {
                if (absolute) {
                    if (ids[k] < b.fv || ids[k] >= b.fv + b.nv) return false;
                } else if (ids[k] >= b.nv) return false;
            }
            j+=n;
        }
    }
    return true;
}
} // namespace


// Uniform XY grid over the floor triangles, so cellAt() (run every frame by update()) tests
// the few triangles that can contain the point instead of every floor of the zone. Each
// grid cell lists the floors whose padded XY bounding box touches it, in ascending floor
// index, so the first-best tie-break of the full scan is unchanged.
struct FloorGrid {
    float ox = 0, oy = 0, inv = 0;
    int w = 0, h = 0;
    uint32_t* start = nullptr; // w*h+1 offsets into items
    uint32_t* items = nullptr;
};
constexpr float kGridMinCell = 8.0f;
constexpr int kGridMaxDim = 64;
constexpr uint32_t kGridMaxItems = 1u << 20; // 4 MB; beyond this the full scan is used

// The barycentric test accepts a point up to 1e-5 of a triangle's size outside it.
void floorBounds(const Floor& f, float* x0, float* y0, float* x1, float* y1) {
    float lx=f.p[0],hx=f.p[0],ly=f.p[1],hy=f.p[1];
    for (int i=1;i<3;++i) {
        lx=std::min(lx,f.p[3*i]); hx=std::max(hx,f.p[3*i]);
        ly=std::min(ly,f.p[3*i+1]); hy=std::max(hy,f.p[3*i+1]);
    }
    const float pad=1e-4f*std::max(hx-lx,hy-ly)+0.01f;
    *x0=lx-pad; *y0=ly-pad; *x1=hx+pad; *y1=hy+pad;
}
void gridRange(const FloorGrid& g,float x0,float y0,float x1,float y1,int* cx0,int* cy0,int* cx1,int* cy1) {
    auto clampi=[](int v,int hi) { return v<0 ? 0 : (v>hi ? hi : v); };
    *cx0=clampi(static_cast<int>((x0-g.ox)*g.inv),g.w-1); *cx1=clampi(static_cast<int>((x1-g.ox)*g.inv),g.w-1);
    *cy0=clampi(static_cast<int>((y0-g.oy)*g.inv),g.h-1); *cy1=clampi(static_cast<int>((y1-g.oy)*g.inv),g.h-1);
}
// Same arithmetic as the original full scan; both paths call it.
inline void testFloor(const Floor& f,const Vec3& feet,float reach,float* best,int* result) {
    const float* a=f.p; const float* b=f.p+3; const float* c=f.p+6;
    const float den=(b[1]-c[1])*(a[0]-c[0])+(c[0]-b[0])*(a[1]-c[1]);
    if (fabsf(den)<1e-8f) return;
    const float u=((b[1]-c[1])*(feet.x-c[0])+(c[0]-b[0])*(feet.y-c[1]))/den;
    const float v=((c[1]-a[1])*(feet.x-c[0])+(a[0]-c[0])*(feet.y-c[1]))/den;
    const float h=u*a[2]+v*b[2]+(1-u-v)*c[2];
    if (u>=-1e-5f && v>=-1e-5f && u+v<=1.00001f && h<=feet.z+reach && h>*best) {
        *best=h; *result=f.cell;
    }
}

// Chunk models are read by a loader thread (core 0, below the main thread's priority,
// like ToonCache) into staging models; the main thread swaps them in from update().
// The open .tz is only read by that thread once load() has returned.
struct Zone::Impl {
    FILE* file = nullptr; // chunk reads; on the device the loader thread opens it
    char path[128] = {};
    bool paused = false; // pauseReads: queue nothing new
    Header h{};
    Chunk* chunks = nullptr;
    uint16_t* vis = nullptr;
    Floor* floors = nullptr;
    FloorGrid grid;
    Trigger* triggers = nullptr;
    bool resident[kMaxChunks] = {};
    uint8_t lod[kMaxChunks] = {};
    // The current plan: which chunks should be resident, at which LOD, nearest first.
    bool desired[kMaxChunks] = {};
    bool inCone[kMaxChunks] = {}; // desired and inside the view this plan will submit
    bool drawnLast[kMaxChunks] = {}; // submitted by the last draw() (describePlan)
    bool card[kMaxChunks] = {};   // in-cone prefix the loading card waits on
    bool letters[kMaxChunks] = {}; // near or far mesh has a MickeyFont sign decal
    uint16_t letterBatches[kMaxChunks] = {}; // letter decals on the richer of the two meshes
    // First open of a file on the device: the per-mesh header checks (one small SD read
    // each, about 70 per street, 100 ms of the arrival frame in Old Azahar) run on the
    // loader thread before any chunk read. Nothing is planned, and the card stays up,
    // until they finish (letters feed the sign picks). A mesh that fails is dropped: its
    // LOD becomes empty, as if the bake had none. The host checks inside load().
    bool modelsPending = false;
    bool modelsDone = false;          // set by the loader thread under lock
    uint8_t badMesh[kMaxChunks] = {}; // bit0 near mesh, bit1 far mesh
    uint32_t modelsUs = 0;
    FILE* meta = nullptr;             // unbuffered handle the checks read through (or the loader opens one)
    uint64_t validKey = 0;
    bool warmDeferred = false;        // warmAround before the first plan
    Vec3 warmFeet{};
    float warmRadius = 0;
    uint8_t choice[kMaxChunks] = {};
    bool failed[kMaxChunks] = {}; // load failed for this plan; retried on the next one
    int retryCountdown = 0;       // updates until failed loads are retried anyway
    uint16_t order[kMaxChunks] = {};
    uint32_t numOrder = 0;
    bool planned = false;
    bool extra[kMaxChunks] = {}; // setExtraVisible: chunks shown beyond the cell's PVS
    bool extraDirty = false;
    Vec3 lastPlan{};
    bool haveCamera = false;
    bool plannedCam = false;
    Vec3 camEye{}, camTarget{}, planEye{}, planFwd{};
    float halfFovV = render::kTopFovYDeg * 0.5f * 3.14159265f / 180.0f; // setCamera's lens, vertical half angle (radians)
    float planHalfFovV = halfFovV;
    float planDist = 0.0f; // draw distance of the last plan (render::setPlaceFar may change it)
    // setFrameReserve: draws / triangles the camera-capped frame leaves for actors (battle).
    uint32_t reserveDraws = 0, reserveTris = 0, planReserveDraws = 0, planReserveTris = 0;
    int cell = -1;
    uint32_t geom = 0, tex = 0, tris = 0, draws = 0;
    // Far meshes of visible-set chunks outside the cone (coverMesh). They sit outside
    // the retain budget, which in-cone near detail fills, under their own allowance.
    uint32_t coverGeom = 0, coverTex = 0;
    // Everything recountZone reads, as of its last full pass. Zone::update recounted
    // three times a frame with nothing changed in between: 0.55 of its 0.85 ms per
    // idle TTC frame in Old 3DS Azahar. Equal inputs give equal counts.
    struct RecountKey {
        bool resident[kMaxChunks], desired[kMaxChunks], inCone[kMaxChunks], parked[kMaxChunks];
        uint8_t lod[kMaxChunks], choice[kMaxChunks];
        uint16_t order[kMaxChunks];
        uint32_t numOrder;
        int cell;
        bool haveCamera;
        Vec3 camEye, camTarget;
        float halfFovV, drawDistance;
        uint32_t reserveDraws, reserveTris;
    };
    RecountKey recountKey{};
    bool recountValid = false;
    // Retain budget. Defaults to the draw budget so a zone never holds more than the
    // Old 3DS sub-budget unless Place raises it on New 3DS. Hidden chunks and parked
    // high meshes count toward it. tris/draws count what draw() will submit.
    uint32_t retainGeom = kGeometryBudget, retainTex = kTextureBudget;
    uint32_t seenAt[kMaxChunks] = {};
    uint32_t plannedTick[kMaxChunks] = {}; // choice==0 assigned; eviction pin ~2 s
    int signNearId[2] = {-1, -1};          // signPick for Old sign mip bias
    uint32_t tick = 1;
    uint8_t turnTicks = 0;
    bool parked[kMaxChunks] = {};   // high mesh kept while lod 1 is what's displayed
    bool keepHigh[kMaxChunks] = {}; // a far read is in flight; don't drop the high mesh
    bool warm[kMaxChunks] = {};
    uint8_t warmLod[kMaxChunks] = {};
    uint16_t warmOrder[kMaxChunks] = {};
    uint32_t numWarm = 0;
    bool preload = false;
    uint32_t detailReloads = 0, loadsQueued = 0;
    uint64_t inflightGeom = 0, inflightTex = 0;
#ifndef __3DS__
    // Host stand-in for the device job slots. update() queues; completeLoads() publishes.
    struct HostJob {
        uint16_t chunk = 0;
        uint8_t lod = 0;
        bool used = false;
    };
    static constexpr int kHostJobs = 4;
    HostJob hostJobs[kHostJobs] = {};
#endif
    float min[3] = {}, max[3] = {};
#ifdef __3DS__
    enum JobState : uint8_t { Free, Queued, Reading, Uploading, Done, Failed };
    struct Job {
        volatile JobState state = Free;
        uint16_t chunk = 0;
        uint8_t lod = 0;
        uint32_t seq = 0; // queue order: the loader takes the oldest, so a re-queued chunk cannot starve another
        render::Model model;
        render::ModelStaging staging; // loader fills the bytes; the main thread uploads
    };
    static constexpr int kJobs = 4;
    render::Model* models = nullptr;
    render::Model* parkedModels = nullptr;
    // Meshes the GPU may still read (submitted since the last frameFence),
    // freed at the next frameFence instead of waiting for the GPU in update.
    // A full list falls back to one frameSync. retiredBytes counts as free
    // linear memory: it is released before any upload this update queues.
    static constexpr int kRetireSlots = 8;
    render::Model retired[kRetireSlots];
    int retiredCount = 0;
    uint32_t retiredBytes = 0;
    bool deferRetirement = false;
    bool submitted[kMaxChunks] = {}; // either eye since the last frameFence
    Job jobs[kJobs];
    uint32_t jobSeq = 0;
    LightLock lock;
    LightEvent wake;
    Thread thread = nullptr;
    volatile bool quit = false;
#endif
};

namespace {
// Header and record checks of every chunk mesh; fills letters, letterBatches and badMesh.
// Returns false when any mesh failed. quit (loader thread) stops early on unload.
bool checkModels(Zone::Impl& z, FILE* meta, const volatile bool* quit) {
    bool all=true;
    for (uint32_t i=0;i<z.h.chunks;++i) {
        if (quit && *quit) return false;
        const Chunk& c=z.chunks[i];
        bool letters=false;
        uint16_t batches=0;
        for (uint8_t lod=0;lod<(z.h.version>=2 ? 2 : 1);++lod) {
            const Chunk mesh=modelInfo(c,lod);
            if (!mesh.size) continue;
            uint16_t n=0;
            if (!validModel(meta, mesh, z.h.poolOff, z.h.poolSize, &letters, &n)) {
                z.badMesh[i]|=static_cast<uint8_t>(1u<<lod);
                all=false;
                continue;
            }
            if (n>batches) batches=n;
        }
        z.letters[i]=letters;
        z.letterBatches[i]=batches;
    }
    return all;
}
} // namespace

#ifdef __3DS__
namespace {
void loaderMain(void* arg) {
    tt::crash::installForThisThread(); // a fault here shows the crash screen, not a silent exit
    Zone::Impl& z = *static_cast<Zone::Impl*>(arg);
    // Both handles are opened here, not on the arrival frame (an SD open each, about a vblank
    // in Old Azahar). A failed open fails every chunk read, as a missing file did in load().
    if (!z.file) {
        z.file = fopen(z.path, "rb");
        if (z.file) setvbuf(z.file, nullptr, _IOFBF, 128 * 1024);
    }
    if (z.modelsPending) {
        const uint64_t t0 = tt::loadprof::nowUs();
        if (!z.meta) {
            z.meta = fopen(z.path, "rb");
            if (z.meta) setvbuf(z.meta, nullptr, _IONBF, 0);
        }
        if (z.meta) checkModels(z, z.meta, &z.quit);
        else memset(z.badMesh, 3, sizeof(z.badMesh));
        if (z.meta) fclose(z.meta);
        z.meta = nullptr;
        z.modelsUs = static_cast<uint32_t>(tt::loadprof::nowUs() - t0);
        LightLock_Lock(&z.lock);
        z.modelsDone = true;
        LightLock_Unlock(&z.lock);
    }
    while (!z.quit) {
        Zone::Impl::Job* job = nullptr;
        LightLock_Lock(&z.lock);
        for (auto& j : z.jobs)
            if (j.state == Zone::Impl::Queued && (!job || j.seq - job->seq > 0x80000000u)) job = &j;
        if (job) job->state = Zone::Impl::Reading;
        LightLock_Unlock(&z.lock);
        if (!job) { LightEvent_Wait(&z.wake); continue; }
        const Chunk d = modelInfo(z.chunks[job->chunk], job->lod);
        // Bytes only. GPU upload is sliced on the main thread so one chunk cannot stall a frame.
        const bool ok = job->staging.read(z.file, d.offset, d.size);
        LightLock_Lock(&z.lock);
        job->state = ok ? Zone::Impl::Uploading : Zone::Impl::Failed;
        LightLock_Unlock(&z.lock);
    }
}
} // namespace
#endif

namespace {
// Best effort: on any failure the grid stays empty and cellAt() scans every floor.
void buildFloorGrid(Zone::Impl& z) {
    const uint32_t n=z.h.floors;
    if (!n) return;
    float lx=INFINITY,ly=INFINITY,hx=-INFINITY,hy=-INFINITY;
    for (uint32_t i=0;i<n;++i) {
        float a,b,c,d;
        floorBounds(z.floors[i],&a,&b,&c,&d);
        lx=std::min(lx,a); ly=std::min(ly,b); hx=std::max(hx,c); hy=std::max(hy,d);
    }
    const float cell=std::max(kGridMinCell,std::max(hx-lx,hy-ly)/kGridMaxDim);
    FloorGrid g;
    g.ox=lx; g.oy=ly; g.inv=1.0f/cell;
    g.w=static_cast<int>((hx-lx)*g.inv)+1; g.h=static_cast<int>((hy-ly)*g.inv)+1;
    if (g.w<1 || g.h<1 || g.w>kGridMaxDim+1 || g.h>kGridMaxDim+1) return;
    const size_t cells=static_cast<size_t>(g.w)*g.h;
    uint32_t* start=static_cast<uint32_t*>(calloc(cells+1,sizeof(uint32_t)));
    if (!start) return;
    uint64_t total=0;
    for (uint32_t i=0;i<n;++i) {
        float a,b,c,d; int x0,y0,x1,y1;
        floorBounds(z.floors[i],&a,&b,&c,&d);
        gridRange(g,a,b,c,d,&x0,&y0,&x1,&y1);
        for (int y=y0;y<=y1;++y) for (int x=x0;x<=x1;++x) { ++start[static_cast<size_t>(y)*g.w+x+1]; ++total; }
    }
    uint32_t* items=total<=kGridMaxItems ? static_cast<uint32_t*>(malloc(static_cast<size_t>(total ? total : 1)*sizeof(uint32_t))) : nullptr;
    if (!items) { free(start); return; }
    for (size_t i=0;i<cells;++i) start[i+1]+=start[i];
    // Fill with a moving cursor per cell, then restore the offsets (shift back by one).
    for (uint32_t i=0;i<n;++i) {
        float a,b,c,d; int x0,y0,x1,y1;
        floorBounds(z.floors[i],&a,&b,&c,&d);
        gridRange(g,a,b,c,d,&x0,&y0,&x1,&y1);
        for (int y=y0;y<=y1;++y) for (int x=x0;x<=x1;++x) items[start[static_cast<size_t>(y)*g.w+x]++]=i;
    }
    for (size_t i=cells;i>0;--i) start[i]=start[i-1];
    start[0]=0;
    g.start=start; g.items=items;
    z.grid=g;
}
} // namespace

Zone::~Zone() { unload(); }
bool Zone::fail(const char* message) {
    snprintf(error_,sizeof(error_),"%s",message);
    return false;
}
void Zone::unload() {
    if (!impl_) return;
#ifdef __3DS__
    const u64 t0=svcGetSystemTick();
    if (impl_->thread) {
        impl_->quit = true;
        LightEvent_Signal(&impl_->wake);
        if (!::tt::gpu::joinBounded(impl_->thread, "zone loader", 2000ULL * 1000 * 1000)) {
            impl_ = nullptr; // still reading chunks: leak the zone rather than free under it
            return;
        }
    }
    // The GPU may still read a mesh submitted since the last frameFence (the frame now being
    // built). Otherwise frameFence's FrameBegin already waited for every earlier frame, so the
    // wait (a vblank, 15 ms of the loading card's first frame) is skipped. A zone that never saw
    // a frameFence (boss, cogdo, level zones) always waits.
    bool gpuMayRead=!impl_->deferRetirement;
    for (uint32_t i=0;i<kMaxChunks && !gpuMayRead;++i) gpuMayRead=impl_->submitted[i];
    const u64 t1=svcGetSystemTick();
    if (gpuMayRead) ::tt::gpu::frameSync();
    const u64 t2=svcGetSystemTick();
    while (impl_->retiredCount) impl_->retired[--impl_->retiredCount].unload();
    delete[] impl_->parkedModels;
    delete[] impl_->models;
    const u64 t3=svcGetSystemTick();
    const u64 perMs=SYSCLOCK_ARM11/1000;
    if (t3-t0>=perMs) TT_LOG("zone unload: join %lu sync %lu free %lu ms", static_cast<unsigned long>((t1-t0)/perMs),
                             static_cast<unsigned long>((t2-t1)/perMs), static_cast<unsigned long>((t3-t2)/perMs));
#endif
    collision_.unload();
    if (impl_->meta) fclose(impl_->meta); // the loader never started, or stopped first
    if (impl_->file) fclose(impl_->file);
    free(impl_->chunks); free(impl_->vis); free(impl_->floors); free(impl_->triggers);
    free(impl_->grid.start); free(impl_->grid.items);
    delete impl_;
    impl_ = nullptr;
}
void Zone::prefetch(const char* path) {
#ifdef __3DS__
    if (!path || strlen(path)>=sizeof(gFront.path)) return;
    if (!strcmp(gFront.path,path) && gFront.ticket!=kNoTicket) return;
    const uint64_t pathKey=fnv64(14695981039346656037ull,path,strlen(path));
    bool kept=false; // block kept from an earlier open: the header and chunk table are enough
    for (const ValidEntry& e:gValid) kept=kept || (e.used && e.block && e.pathKey==pathKey);
    if (gFront.ticket!=kNoTicket) AssetLoader::cancel(gFront.ticket);
    snprintf(gFront.path,sizeof(gFront.path),"%s",path);
    gFront.ticket=AssetLoader::requestHead(path, sizeof(Header), kept ? tableSizer : frontSizer); // busy: next frame
#else
    (void)path;
#endif
}
void Zone::dropPrefetch() {
#ifdef __3DS__
    if (gFront.ticket!=kNoTicket) AssetLoader::cancel(gFront.ticket);
    gFront=FrontAhead{};
#endif
}
bool Zone::load(const char* path) {
    const uint64_t metaT0 = tt::loadprof::nowUs();
    unload();
    error_[0]=0;
    if (!path || !*path) return fail("zone: invalid path");
    impl_ = new(std::nothrow) Impl;
    if (!impl_) return fail("zone: out of heap");
    Impl& z=*impl_;
    gReadCount=0;
    if (strlen(path)>=sizeof(z.path)) { unload(); return fail("zone: path too long"); }
    snprintf(z.path,sizeof(z.path),"%s",path);
#ifndef __3DS__
    z.file=fopen(path,"rb");
    if (!z.file) { unload(); return fail("zone: cannot open"); }
    setvbuf(z.file, nullptr, _IOFBF, 128 * 1024);
#endif
    // Metadata is many small reads scattered over the file. Through the loader's 128 KiB
    // buffer each seek refilled a whole block (about 4 MiB of SD reads to open 2200.tz),
    // so validation reads exact sizes through its own unbuffered handle, opened only when
    // something is not already in memory: the front block read ahead during the departure
    // movie (Zone::prefetch) holds the header, chunk table and every metadata section.
    FILE* meta=nullptr;
    bool metaTried=false;
    auto openMeta=[&]() -> FILE* {
        if (!metaTried) {
            metaTried=true;
            meta=fopen(path,"rb");
            if (meta) setvbuf(meta, nullptr, _IONBF, 0);
        }
        return meta;
    };
    uint8_t* front=nullptr;
    uint32_t frontSize=0, frontFile=0;
#ifdef __3DS__
    takeFront(path, front, frontSize, frontFile);
#endif
    const bool frontAhead=front!=nullptr;
    auto readMeta=[&](uint32_t off, void* dst, uint32_t bytes) {
        if (front && off<=frontSize && bytes<=frontSize-off) { memcpy(dst, front+off, bytes); return true; }
        FILE* m=openMeta();
        return m && readAt(m,off,dst,bytes);
    };
    bool ok=readMeta(0,&z.h,sizeof(z.h));
    Header& h=z.h;
    ok=ok && !memcmp(h.magic,"TZ01",4) && h.version>=1 && h.version<=3 && !h.flags &&
       (h.version==3 || (!h.poolOff && !h.poolSize)) &&
       h.branch>0 && h.branch<=65535 && h.chunks>0 && h.chunks<=kMaxChunks &&
       h.vis<=kMaxChunks*kMaxChunks && h.floors<=100000 && h.triggers<=4096 && h.size<=128u*1024*1024;
    const uint32_t stride=h.version>=2 ? 104 : 80;
    if (ok) {
        long fileSize=-1;
        if (front) fileSize=static_cast<long>(frontFile);
        else if (FILE* m=openMeta()) fileSize=fseek(m,0,SEEK_END)==0 ? ftell(m) : -1;
        ok=fileSize==static_cast<long>(h.size) &&
           section(h.chunkOff,h.chunks,stride,h.size) && section(h.visOff,h.vis,2,h.size) &&
           section(h.floorOff,h.floors,40,h.size) && section(h.triggerOff,h.triggers,156,h.size) &&
           h.collisionSize>=96 && h.collisionSize<=8u*1024*1024 && section(h.collisionOff,h.collisionSize,1,h.size) &&
           (!h.poolSize || section(h.poolOff,h.poolSize,1,h.size));
    }
    if (ok) {
        z.chunks=static_cast<Chunk*>(calloc(h.chunks,sizeof(Chunk)));
        z.vis=static_cast<uint16_t*>(calloc(h.vis ? h.vis : 1,2));
        z.floors=static_cast<Floor*>(calloc(h.floors ? h.floors : 1,40));
        z.triggers=static_cast<Trigger*>(calloc(h.triggers ? h.triggers : 1,156));
        ok=z.chunks && z.vis && z.floors && z.triggers;
    }
    if (ok && stride==sizeof(Chunk)) ok=readMeta(h.chunkOff,z.chunks,h.chunks*stride); // v2+: one read
    else for (uint32_t i=0;ok && i<h.chunks;++i) {
        ok=readMeta(h.chunkOff+i*stride,&z.chunks[i],stride);
    }
    uint64_t validKey=0;
    ValidEntry* cached=nullptr; // this file's entry: its block, and its models when modelsKnown
    if (ok) {
        validKey=fnv64(fnv64(fnv64(14695981039346656037ull,path,strlen(path)),&h,sizeof(h)),z.chunks,h.chunks*sizeof(Chunk));
        for (ValidEntry& e:gValid) if (e.used && e.key==validKey && e.chunks==h.chunks) cached=&e;
        if (cached) cached->pathKey=fnv64(14695981039346656037ull,path,strlen(path));
    }
    const bool modelsKnown=cached && cached->modelsKnown;
    z.validKey=validKey;
    // The front block: kept from an earlier open, else read whole (one read, not five).
    // Sections are validated above, so their ends cannot wrap.
    uint32_t blockEnd=0;
    if (ok) {
        const uint32_t ends[]={h.chunkOff+h.chunks*stride, h.visOff+h.vis*2, h.floorOff+h.floors*40,
                               h.triggerOff+h.triggers*156, h.collisionOff+h.collisionSize};
        for (uint32_t e:ends) blockEnd=std::max(blockEnd,e);
    }
    const uint8_t* block=cached && cached->block && cached->blockEnd==blockEnd ? cached->block : nullptr;
    uint8_t* readBlock=nullptr;
    if (ok && !block && front && frontSize==blockEnd) { // read ahead: the buffer becomes the block
        readBlock=front;
        front=nullptr;
        block=readBlock;
    } else if (ok && !block && blockEnd<=kMetaBlockCap) {
        readBlock=static_cast<uint8_t*>(malloc(blockEnd));
        if (readBlock && !readMeta(0,readBlock,blockEnd)) { free(readBlock); readBlock=nullptr; ok=false; }
        block=readBlock;
    }
    free(front); // a kept block was used instead (the front held the chunk table), or the sizes disagree
    front=nullptr;
    const bool blockKnown=block && !readBlock;
    auto getAt=[&](uint32_t off, void* dst, uint32_t bytes) {
        if (block) { memcpy(dst, block+off, bytes); return true; }
        return readMeta(off, dst, bytes); // larger than the cap, or no heap for it
    };
    ok=ok && getAt(h.visOff,z.vis,h.vis*2) &&
       getAt(h.floorOff,z.floors,h.floors*40) && getAt(h.triggerOff,z.triggers,h.triggers*156);
    for (uint32_t i=0;ok && i<h.chunks;++i) {
        const Chunk& c=z.chunks[i];
        ok=c.zone>0 && c.zone<=65535 && c.firstVis<=h.vis && c.numVis<=h.vis-c.firstVis &&
           c.firstFloor<=h.floors && c.numFloors<=h.floors-c.firstFloor && bounds(c.min,c.max) && memchr(c.name,0,12);
        if (!ok) break;
        bool self=false;
        for (uint32_t j=0;j<c.numVis;++j) {
            const uint16_t id=z.vis[c.firstVis+j];
            if (id>=h.chunks || (j && id<=z.vis[c.firstVis+j-1])) { ok=false; break; }
            if (id==i) self=true;
        }
        ok=ok && self;
        for (uint32_t j=0;ok && j<c.numFloors;++j) {
            const Floor& f=z.floors[c.firstFloor+j];
            ok=f.cell==i && f.zone==c.zone;
        }
        if (c.size) ok=ok && section(c.offset,c.size,1,h.size);
        else ok=ok && !(c.offset || c.geom || c.tex || c.draws || c.tris);
        if (h.version>=2) {
            const Chunk low=modelInfo(c,1);
            if (low.size) ok=ok && section(low.offset,low.size,1,h.size);
            else ok=ok && !(low.offset || low.geom || low.tex || low.draws || low.tris);
        }
        if (modelsKnown) {
            z.letters[i]=cached->letters[i];
            z.letterBatches[i]=cached->batches[i];
        }
    }
    // Sections must be disjoint, including blobs (prevents aliasing metadata).
    uint32_t starts[kMaxChunks*2+6], ends[kMaxChunks*2+6];
    int ranges=0;
    auto addRange=[&](uint32_t off,uint32_t size) {
        if (size) { starts[ranges]=off; ends[ranges++]=off+size; }
    };
    if (ok) {
        addRange(h.chunkOff,h.chunks*stride); addRange(h.visOff,h.vis*2);
        addRange(h.floorOff,h.floors*40); addRange(h.triggerOff,h.triggers*156);
        addRange(h.collisionOff,h.collisionSize); addRange(h.poolOff,h.poolSize);
        for (uint32_t i=0;i<h.chunks;++i) {
            addRange(z.chunks[i].offset,z.chunks[i].size);
            if (h.version>=2) addRange(z.chunks[i].lowOffset,z.chunks[i].lowSize);
        }
        for (int i=0;i<ranges;++i) for (int j=i+1;j<ranges;++j)
            if (starts[i]<ends[j] && starts[j]<ends[i]) ok=false;
    }
    for (uint32_t i=0;ok && i<h.floors;++i) {
        const Floor& f=z.floors[i];
        ok=f.cell<h.chunks && f.zone==z.chunks[f.cell].zone;
        for (float p:f.p) ok=ok && std::isfinite(p);
    }
    for (uint32_t i=0;ok && i<h.triggers;++i) {
        const Trigger& t=z.triggers[i];
        ok=bounds(t.min,t.max) && t.kind<=2 && memchr(t.name,0,64) && memchr(t.owner,0,64);
    }
    for (uint32_t i=0;ok && i<h.chunks;++i) {
        uint64_t geom=0,tex=0,draws=0,tris=0;
        const Chunk& c=z.chunks[i];
        for (uint32_t j=0;j<c.numVis;++j) {
            const Chunk v=modelInfo(z.chunks[z.vis[c.firstVis+j]],h.version>=2 ? 1 : 0);
            geom+=v.geom; tex+=v.tex; draws+=v.draws; tris+=v.tris;
        }
        ok=geom<=kGeometryBudget && tex<=kTextureBudget && draws<=150 && (h.version==1 || tris<=kTriangleBudget);
    }
    // Mesh headers last, once every section and blob range is known to be sane.
    if (ok && !modelsKnown) {
#ifdef __3DS__
        z.modelsPending=true; // the loader thread checks them through this handle
#else
        ok=openMeta() && checkModels(z, meta, nullptr);
#endif
    }
    const uint64_t validT1 = tt::loadprof::nowUs();
    const uint32_t validReads = gReadCount;
    if (ok && block) ok=collision_.loadFromMemory(block+h.collisionOff,h.collisionSize,"tz collision");
    else if (ok) ok=openMeta() && collision_.loadFrom(meta,h.collisionOff,h.collisionSize,"tz collision");
    if (meta && ok && z.modelsPending) z.meta=meta; // unload() closes it if the thread never runs
    // (with no handle open here, the loader thread opens its own)
    else if (meta) fclose(meta);
    if (ok) {
        ValidEntry* e=cached;
        if (!e) { // least recently opened slot
            e=&gValid[0];
            for (ValidEntry& v:gValid) if (v.used<e->used) e=&v;
            free(e->block);
            e->block=nullptr;
            e->key=validKey;
            e->pathKey=fnv64(14695981039346656037ull,path,strlen(path));
            e->chunks=h.chunks;
            e->modelsKnown=false;
        }
        if (!e->modelsKnown && !z.modelsPending) { // checked just now (host)
            memcpy(e->letters,z.letters,sizeof(e->letters));
            memcpy(e->batches,z.letterBatches,sizeof(e->batches));
            e->modelsKnown=true;
        }
        e->used=++gValidUse;
        if (readBlock) {
            free(e->block);
            e->block=readBlock;
            e->blockEnd=blockEnd;
            readBlock=nullptr;
        }
        for (;;) { // keep only the newest blocks
            int kept=0;
            ValidEntry* oldest=nullptr;
            for (ValidEntry& v:gValid) if (v.block) {
                ++kept;
                if (!oldest || v.used<oldest->used) oldest=&v;
            }
            if (kept<=kKeptBlocks) break;
            free(oldest->block);
            oldest->block=nullptr;
        }
    }
    free(readBlock);
    TT_LOG("zone open: validate %lu ms (%lu reads%s%s), collision %lu ms",
           static_cast<unsigned long>((validT1 - metaT0) / 1000), static_cast<unsigned long>(validReads),
           frontAhead ? ", front read ahead" : "",
           modelsKnown ? (blockKnown ? ", models and block known" : ", models known")
                       : (z.modelsPending ? (blockKnown ? ", block known, models on loader" : ", models on loader")
                                          : (blockKnown ? ", block known" : "")),
           static_cast<unsigned long>((tt::loadprof::nowUs() - validT1) / 1000));
#ifdef __3DS__
    if (ok) {
        z.models=new(std::nothrow) render::Model[h.chunks];
        z.parkedModels=new(std::nothrow) render::Model[h.chunks];
        ok=z.models && z.parkedModels;
    }
#endif
    tt::loadprof::addMeta(static_cast<uint32_t>(tt::loadprof::nowUs() - metaT0));
    tt::loadprof::noteZone(path);
    if (!ok) { unload(); return fail("zone: invalid TZ/model/collision, budget, heap or I/O failure"); }
#ifdef __3DS__
    LightLock_Init(&z.lock);
    LightEvent_Init(&z.wake, RESET_ONESHOT);
    z.thread = threadCreate(loaderMain, &z, 32 * 1024, 0x31, 0, false);
    if (!z.thread) { unload(); return fail("zone: cannot start loader thread"); }
#endif
    buildFloorGrid(z);
    bool firstBounds=true;
    for (uint32_t i=0;i<h.chunks;++i) if (z.chunks[i].size) {
        for (int a=0;a<3;++a) {
            z.min[a]=firstBounds ? z.chunks[i].min[a] : std::min(z.min[a],z.chunks[i].min[a]);
            z.max[a]=firstBounds ? z.chunks[i].max[a] : std::max(z.max[a],z.chunks[i].max[a]);
        }
        firstBounds=false;
    }
    return true;
}

int Zone::cellAt(const Vec3& feet,float reach) const {
    if (!impl_ || !std::isfinite(feet.x) || !std::isfinite(feet.y) || !std::isfinite(feet.z) ||
        !std::isfinite(reach) || reach<0) return -1;
    const FloorGrid& g=impl_->grid;
    if (!g.start) return cellAtReference(feet,reach);
    const float fx=(feet.x-g.ox)*g.inv,fy=(feet.y-g.oy)*g.inv;
    if (!(fx>=0 && fy>=0 && fx<static_cast<float>(g.w) && fy<static_cast<float>(g.h))) return -1; // no padded floor box here
    const size_t at=static_cast<size_t>(static_cast<int>(fy))*g.w+static_cast<size_t>(static_cast<int>(fx));
    float best=-INFINITY;
    int result=-1;
    for (uint32_t k=g.start[at];k<g.start[at+1];++k) testFloor(impl_->floors[g.items[k]],feet,reach,&best,&result);
    return result;
}
int Zone::cellAtReference(const Vec3& feet,float reach) const {
    if (!impl_ || !std::isfinite(feet.x) || !std::isfinite(feet.y) || !std::isfinite(feet.z) ||
        !std::isfinite(reach) || reach<0) return -1;
    float best=-INFINITY;
    int result=-1;
    for (uint32_t i=0;i<impl_->h.floors;++i) testFloor(impl_->floors[i],feet,reach,&best,&result);
    return result;
}
uint16_t Zone::zoneAt(const Vec3& p,float reach) const {
    const int cell=cellAt(p,reach);
    return cell<0 ? 0 : static_cast<uint16_t>(impl_->chunks[cell].zone);
}
// Top-screen vertical FOV (Renderer::kFovYDeg) at 400x240, unless setCamera names another lens.
constexpr float kHalfFovV = render::kTopFovYDeg * 0.5f * 3.14159265f / 180.0f;
constexpr float kConeMargin = 4.0f * 3.14159265f / 180.0f;
constexpr float kCamMove2 = 16.0f;
constexpr float kCamTurnDot = 0.99756405f; // cos(4 deg): replan within the cone margin
// The loading card waits for the in-cone prefix that covers this much of the
// cone's projected area, not for every far mesh. A chunk at least this fraction
// of the largest chunk is still waited on, so a second big building is not a
// blob behind the card.
constexpr float kCardCoverage = 0.80f;
constexpr float kCardProminent = 0.20f;
constexpr int kMaxPublishPerUpdate = 2;
#ifdef __3DS__
// Main-thread GPU upload per update. One slice stays well under a 33 ms frame.
constexpr uint32_t kUploadBudgetUs = 8000;
// Spread mesh publishes so place+upload stay near one frame budget.
// Old 3DS linear heap is 24 MB. Non-cone chunks are evicted below this free floor.
// Kept in this block: the host build does not link linearSpaceFree, and a
// file-scope constant there is an unused-const warning under clang.
constexpr uint32_t kLinearHeadroom = 12u * 1024u * 1024u;
// The far mesh of a visible-set chunk behind the camera may load and stay down to this
// lower floor. TTC sits near 12 MiB free, so under the floor above nothing outside the
// cone was ever resident and every turn uncovered empty chunks (FLICKER.md).
constexpr uint32_t kFarHeadroom = 8u * 1024u * 1024u;
#endif

void cameraBasis(const Vec3& eye, const Vec3& target, Vec3& fwd, Vec3& right, Vec3& up) {
    fwd = Vec3{target.x - eye.x, target.y - eye.y, target.z - eye.z};
    const float len = sqrtf(fwd.x * fwd.x + fwd.y * fwd.y + fwd.z * fwd.z);
    if (len < 1e-4f) fwd = Vec3{1, 0, 0};
    else { fwd.x /= len; fwd.y /= len; fwd.z /= len; }
    // right = normalize(cross(worldUp, forward)), worldUp = +Z.
    right = Vec3{-fwd.y, fwd.x, 0};
    const float rl = sqrtf(right.x * right.x + right.y * right.y);
    if (rl < 1e-4f) right = Vec3{1, 0, 0};
    else { right.x /= rl; right.y /= rl; }
    up = Vec3{fwd.y * right.z - fwd.z * right.y,
              fwd.z * right.x - fwd.x * right.z,
              fwd.x * right.y - fwd.y * right.x};
}

// True when the chunk's bounding sphere can meet the view cone. The cone is a few
// degrees wider than the frustum, so a chunk this accepts is the one draw() may submit.
bool inView(const Chunk& c, const Vec3& eye, const Vec3& fwd, const Vec3& right, const Vec3& up, float drawDist,
            float halfFovV) {
    if (distance2(eye, c) > drawDist * drawDist) return false;
    const float cx = (c.min[0] + c.max[0]) * 0.5f;
    const float cy = (c.min[1] + c.max[1]) * 0.5f;
    const float cz = (c.min[2] + c.max[2]) * 0.5f;
    const float dx = c.max[0] - c.min[0], dy = c.max[1] - c.min[1], dz = c.max[2] - c.min[2];
    const float rad = 0.5f * sqrtf(dx * dx + dy * dy + dz * dz);
    const float vx = cx - eye.x, vy = cy - eye.y, vz = cz - eye.z;
    const float dist = sqrtf(vx * vx + vy * vy + vz * vz);
    if (dist <= rad + 0.5f) return true;
    const float along = vx * fwd.x + vy * fwd.y + vz * fwd.z;
    if (along < -rad) return false;
    const float halfH = atanf(tanf(halfFovV) * (400.0f / 240.0f));
    const float extra = asinf(rad / dist > 1.0f ? 1.0f : rad / dist);
    const float denom = along > 1e-3f ? along : 1e-3f;
    const float angH = atan2f(fabsf(vx * right.x + vy * right.y + vz * right.z), denom);
    const float angV = atan2f(fabsf(vx * up.x + vy * up.y + vz * up.z), denom);
    return angH <= halfH + extra + kConeMargin && angV <= halfFovV + extra + kConeMargin;
}

// A far read of an in-cone chunk that does not already show its near mesh is the
// loading card's payload. `choice` may already be the near mesh; dropping this
// upload would leave the card waiting on that larger read.
static bool keepCardFar(uint8_t lod, bool desired, bool inCone, bool nearHeld) {
    return lod==1 && desired && inCone && !nearHeld;
}

// Projected-area proxy (radius/distance)^2. No separate projection matrix: the
// sort and the card only need chunks ordered by how much of the screen they cover.
static float screenRank(const Chunk& c, const Vec3& eye) {
    const float dx=c.max[0]-c.min[0], dy=c.max[1]-c.min[1], dz=c.max[2]-c.min[2];
    const float rad=0.5f*sqrtf(dx*dx+dy*dy+dz*dz);
    float dist=sqrtf(distance2(eye, c));
    if (dist<1.0f) dist=1.0f;
    const float q=rad/dist;
    return q*q;
}

// Both caps apply to every chunk the frame submits. A chunk that does not fit is
// left resident (its replacement may still be uploading) but it is not counted.
constexpr uint32_t kSubmitDrawCap = 150;
bool admitFrame(uint32_t& draws, uint32_t& tris, uint32_t addD, uint32_t addT, uint32_t drawCap = kSubmitDrawCap,
                uint32_t triCap = Zone::kTriangleBudget) {
    if (draws + addD > drawCap || tris + addT > triCap) return false;
    draws += addD;
    tris += addT;
    return true;
}

// When the submitted set is over the cap, near meshes stay and far meshes are skipped first.
// Turning toward a visible-set chunk with no mesh left a hole until its read
// finished: the near meshes in view fill the Old retain budget, so nothing behind
// the camera stayed resident. Its far mesh is cheap; keep it under this allowance,
// and retain plus cover inside the zone's 6 / 8 MiB sub-budgets (Old 1 / 2 MiB).
constexpr uint64_t kCoverGeom = 1u * 1024u * 1024u;
constexpr uint64_t kCoverTex = 2u * 1024u * 1024u;
uint64_t coverCap(uint64_t retain, uint64_t budget, uint64_t most) {
    return retain >= budget ? 0 : std::min(most, budget - retain);
}
bool coverMesh(const Zone::Impl& z, uint32_t i) {
    return z.h.version >= 2 && z.desired[i] && !z.inCone[i] && z.lod[i] == 1 && !z.parked[i] &&
           z.choice[i] == 1;
}
bool sameRecount(const Zone::Impl& z, float drawDistance) {
    const auto& k = z.recountKey;
    const size_t n = z.h.chunks;
    auto same3 = [](const Vec3& a, const Vec3& b) { return a.x == b.x && a.y == b.y && a.z == b.z; };
    return z.recountValid && k.numOrder == z.numOrder && k.cell == z.cell && k.haveCamera == z.haveCamera &&
           same3(k.camEye, z.camEye) && same3(k.camTarget, z.camTarget) && k.halfFovV == z.halfFovV &&
           k.drawDistance == drawDistance && k.reserveDraws == z.reserveDraws && k.reserveTris == z.reserveTris &&
           !memcmp(k.resident, z.resident, n) && !memcmp(k.desired, z.desired, n) &&
           !memcmp(k.inCone, z.inCone, n) && !memcmp(k.parked, z.parked, n) && !memcmp(k.lod, z.lod, n) &&
           !memcmp(k.choice, z.choice, n) && !memcmp(k.order, z.order, z.numOrder * sizeof(z.order[0]));
}
void keepRecount(Zone::Impl& z, float drawDistance) {
    auto& k = z.recountKey;
    const size_t n = z.h.chunks;
    memcpy(k.resident, z.resident, n);
    memcpy(k.desired, z.desired, n);
    memcpy(k.inCone, z.inCone, n);
    memcpy(k.parked, z.parked, n);
    memcpy(k.lod, z.lod, n);
    memcpy(k.choice, z.choice, n);
    memcpy(k.order, z.order, z.numOrder * sizeof(z.order[0]));
    k.numOrder = z.numOrder;
    k.cell = z.cell;
    k.haveCamera = z.haveCamera;
    k.camEye = z.camEye;
    k.camTarget = z.camTarget;
    k.halfFovV = z.halfFovV;
    k.drawDistance = drawDistance;
    k.reserveDraws = z.reserveDraws;
    k.reserveTris = z.reserveTris;
    z.recountValid = true;
}
void recountZone(Zone::Impl& z) {
    const float drawDistance = tt::render::activeQuality().drawDistance;
    if (sameRecount(z, drawDistance)) return;
    keepRecount(z, drawDistance);
    z.geom = z.tex = 0;
    z.coverGeom = z.coverTex = 0;
    for (uint32_t i = 0; i < z.h.chunks; ++i) {
        if (z.resident[i] && coverMesh(z, i)) {
            const Chunk d = modelInfo(z.chunks[i], 1);
            z.coverGeom += d.geom;
            z.coverTex += d.tex;
        } else if (z.resident[i]) {
            const Chunk d = modelInfo(z.chunks[i], z.lod[i]);
            z.geom += d.geom;
            z.tex += d.tex;
        }
        if (z.parked[i] && !(z.resident[i] && z.lod[i] == 0)) {
            z.geom += z.chunks[i].geom;
            z.tex += z.chunks[i].tex;
        }
    }
    z.tris = z.draws = 0;
    if (!z.haveCamera) {
        uint32_t nearDraws = 0, nearTris = 0, farDraws = 0, farTris = 0;
        for (uint32_t i = 0; i < z.h.chunks; ++i) {
            if (!z.resident[i] || !z.desired[i]) continue;
            const Chunk d = modelInfo(z.chunks[i], z.lod[i]);
            if (!d.size) continue;
            if (z.lod[i] == 0) {
                uint32_t dr = nearDraws, tr = nearTris;
                if (admitFrame(dr, tr, d.draws, d.tris)) { nearDraws = dr; nearTris = tr; }
            } else {
                uint32_t dr = nearDraws + farDraws, tr = nearTris + farTris;
                if (admitFrame(dr, tr, d.draws, d.tris)) { farDraws += d.draws; farTris += d.tris; }
            }
        }
        z.draws = nearDraws + farDraws;
        z.tris = nearTris + farTris;
        return;
    }
    Vec3 fwd{}, right{}, up{};
    cameraBasis(z.camEye, z.camTarget, fwd, right, up);
    const float dist = tt::render::activeQuality().drawDistance;
    uint32_t nearDraws = 0, nearTris = 0, farDraws = 0, farTris = 0;
    const bool reserve = z.h.version >= 2; // the same caps the plan used (setFrameReserve)
    const uint32_t subCap = kSubmitDrawCap - (reserve ? z.reserveDraws : 0u);
    const uint32_t triCap = Zone::kTriangleBudget - (reserve ? z.reserveTris : 0u);
    bool seen[Zone::kMaxChunks] = {};
    auto viewedChunk=[&](uint32_t i) -> bool {
        if (i >= z.h.chunks || !z.resident[i] || z.parked[i]) return false;
        const Chunk mesh = modelInfo(z.chunks[i], z.lod[i]);
        if (!mesh.size || distance2(z.camEye, z.chunks[i]) > dist * dist) return false;
        const bool viewed = static_cast<int>(i) == z.cell ||
                            inView(z.chunks[i], z.camEye, fwd, right, up, dist, z.halfFovV);
        if (!viewed) return false;
        if (z.h.version >= 2 && static_cast<int>(i) != z.cell && !z.inCone[i] && z.lod[i] != 1)
            return false;
        return true;
    };
    auto admitMesh=[&](uint32_t i) {
        if (seen[i] || !viewedChunk(i)) return;
        seen[i] = true;
        const Chunk mesh = modelInfo(z.chunks[i], z.lod[i]);
        if (z.lod[i] == 0) {
            uint32_t dr = nearDraws, tr = nearTris;
            if (admitFrame(dr, tr, mesh.draws, mesh.tris, subCap, triCap)) { nearDraws = dr; nearTris = tr; }
        } else {
            uint32_t dr = nearDraws + farDraws, tr = nearTris + farTris;
            if (admitFrame(dr, tr, mesh.draws, mesh.tris, subCap, triCap)) { farDraws += mesh.draws; farTris += mesh.tris; }
        }
    };
    for (uint32_t j = 0; j < z.numOrder; ++j) {
        const uint16_t id = z.order[j];
        if (!viewedChunk(id) || z.lod[id] != 0) continue;
        admitMesh(id);
    }
    for (uint32_t i = 0; i < z.h.chunks; ++i) {
        if (!viewedChunk(i) || z.lod[i] != 0) continue;
        admitMesh(i);
    }
    memset(seen, 0, sizeof(seen));
    // Largest on screen first: when the caps bite, the small distant fars drop,
    // not the big one beside the camera (Silly Street showed sky through it).
    auto farPriority=[&](uint16_t a, uint16_t b) {
        const bool standA=z.choice[a]==0, standB=z.choice[b]==0;
        if (standA!=standB) return standA;
        const float ra=screenRank(z.chunks[a], z.camEye), rb=screenRank(z.chunks[b], z.camEye);
        return ra != rb ? ra > rb : a < b;
    };
    uint16_t farIds[Zone::kMaxChunks];
    uint32_t nfar = 0;
    for (uint32_t i = 0; i < z.h.chunks; ++i)
        if (viewedChunk(i) && z.lod[i] == 1) farIds[nfar++] = static_cast<uint16_t>(i);
    for (uint32_t a = 1; a < nfar; ++a) {
        const uint16_t id = farIds[a];
        uint32_t at = a;
        while (at > 0 && farPriority(id, farIds[at - 1])) {
            farIds[at] = farIds[at - 1];
            --at;
        }
        farIds[at] = id;
    }
    for (uint32_t j = 0; j < nfar; ++j) admitMesh(farIds[j]);
    z.draws = nearDraws + farDraws;
    z.tris = nearTris + farTris;
}

#ifdef __3DS__
void Zone::frameFence() {
    if (!impl_) return;
    memset(impl_->submitted, 0, sizeof(impl_->submitted));
    while (impl_->retiredCount) impl_->retired[--impl_->retiredCount].unload();
    impl_->retiredBytes = 0;
    impl_->deferRetirement = true;
}
#endif

bool Zone::update(const Vec3& feet,CellChanged callback,void* user,float reach) {
    if (!impl_) return fail("zone: update before load");
    Impl& z=*impl_;
#ifdef __3DS__
    if (z.modelsPending) {
        LightLock_Lock(&z.lock);
        const bool done=z.modelsDone;
        LightLock_Unlock(&z.lock);
        if (!done) return true; // the loader thread is still checking mesh headers
        z.modelsPending=false;
        uint32_t bad=0;
        for (uint32_t i=0;i<z.h.chunks;++i) {
            if (!z.badMesh[i]) continue;
            Chunk& c=z.chunks[i];
            if (z.badMesh[i]&1) { c.offset=0; c.size=0; c.geom=0; c.tex=0; c.draws=0; c.tris=0; ++bad; }
            if (z.badMesh[i]&2) { c.lowOffset=0; c.lowSize=0; c.lowGeom=0; c.lowTex=0; c.lowDraws=0; c.lowTris=0; ++bad; }
            TT_LOG("zone: chunk %lu %s: bad %s mesh dropped", static_cast<unsigned long>(i), c.name,
                   (z.badMesh[i]&3)==3 ? "near and far" : (z.badMesh[i]&1) ? "near" : "far");
        }
        if (!bad) // remembered for the next open of the same file
            for (ValidEntry& e:gValid) if (e.used && e.key==z.validKey && e.chunks==z.h.chunks) {
                memcpy(e.letters,z.letters,sizeof(e.letters));
                memcpy(e.batches,z.letterBatches,sizeof(e.batches));
                e.modelsKnown=true;
            }
        TT_LOG("zone open: models checked on loader in %lu ms (%lu bad)",
               static_cast<unsigned long>(z.modelsUs/1000), static_cast<unsigned long>(bad));
    }
#endif
    if (z.warmDeferred && z.planned) { // asked for while the meshes were being checked
        z.warmDeferred=false;
        warmAround(z.warmFeet,z.warmRadius);
    }
    int next=cellAt(feet,reach);
    // No tagged floor underfoot (a tunnel mouth on arrival, a prop top, a slope the
    // floor tags miss): use the cell whose bounds contain the toon, else the nearest
    // one. Only before the first plan, or in a playground grid, where every cell is
    // the same server zone. A street keeps its cell (the cell names the interest
    // zone), but still replans below as the toon and camera move: returning -1 here
    // froze the plan, and a toon on an untagged spot of TTC saw sky through the ground.
    bool oneZone=true;
    for (uint32_t i=1;i<z.h.chunks && oneZone;++i) oneZone=z.chunks[i].zone==z.chunks[0].zone;
    if (next<0 && (z.cell<0 || oneZone)) {
        float bestD=INFINITY;
        for (uint32_t i=0;i<z.h.chunks;++i) {
            const Chunk& c=z.chunks[i];
            if (!c.numVis) continue;
            const float dx=std::max({c.min[0]-feet.x,0.0f,feet.x-c.max[0]});
            const float dy=std::max({c.min[1]-feet.y,0.0f,feet.y-c.max[1]});
            const float d=dx*dx+dy*dy;
            if (d<bestD) { bestD=d; next=static_cast<int>(i); }
        }
    }
    if (next<0) next=z.cell;
    bool replan=next>=0 && (next!=z.cell || !z.planned || z.extraDirty);
    const bool extrasChanged=replan && z.extraDirty;
    if (next>=0 && !replan && z.h.version>=2) {
        const float dx=feet.x-z.lastPlan.x,dy=feet.y-z.lastPlan.y,dz=feet.z-z.lastPlan.z;
        replan=dx*dx+dy*dy+dz*dz>=16.0f; // avoid churn for tiny movements
    }
    Vec3 fwd{}, right{}, up{};
    if (z.haveCamera) cameraBasis(z.camEye, z.camTarget, fwd, right, up);
    if (next>=0 && !replan && z.haveCamera && !z.plannedCam) replan=true;
    // A place far set after the first plan (Cog HQ hoods) must add the chunks past the PVS.
    if (next>=0 && !replan && z.planDist!=tt::render::activeQuality().drawDistance) replan=true;
    if (next>=0 && !replan && (z.planReserveDraws!=z.reserveDraws || z.planReserveTris!=z.reserveTris)) replan=true;
    if (next>=0 && !replan && z.haveCamera && z.plannedCam) {
        const float dx=z.camEye.x-z.planEye.x, dy=z.camEye.y-z.planEye.y, dz=z.camEye.z-z.planEye.z;
        const float facing=fwd.x*z.planFwd.x+fwd.y*z.planFwd.y+fwd.z*z.planFwd.z;
        replan=dx*dx+dy*dy+dz*dz>=kCamMove2 || facing<kCamTurnDot || z.halfFovV!=z.planHalfFovV;
    }
    if (replan) {
        const Chunk& c=z.chunks[next];
        memset(z.desired,0,sizeof(z.desired));
        memset(z.choice,0,sizeof(z.choice));
        memset(z.failed,0,sizeof(z.failed));
        memset(z.card,0,sizeof(z.card));
        uint64_t geom=0,tex=0;
        uint32_t count=0;
        const tt::render::Quality& quality = tt::render::activeQuality();
        const float draw2 = quality.drawDistance * quality.drawDistance;
        auto want=[&](uint16_t id) {
            if (z.desired[id]) return;
            // The cell underfoot always stays. Chunks past the profile draw distance stay
            // out of linear memory; fog has already hidden them. New 3DS asks for more.
            if (id != static_cast<uint16_t>(next) && distance2(feet, z.chunks[id]) > draw2) return;
            z.desired[id]=true;
            z.choice[id]=z.h.version>=2 ? 1 : 0;
            z.order[count++]=id;
            const Chunk d=modelInfo(z.chunks[id],z.choice[id]);
            geom+=d.geom; tex+=d.tex;
        };
        for (uint32_t j=0;j<c.numVis;++j) want(z.vis[c.firstVis+j]);
        for (uint32_t i=0;i<z.h.chunks;++i) if (z.extra[i]) want(static_cast<uint16_t>(i));
        // Cog HQ hoods see past the baked vis radius (render::setPlaceFar: stock camera far
        // 900 to 3000). A playground grid's vis list is only that radius, so in-view chunks
        // out to the place far join too; the frame caps below keep the nearest first.
        if (z.haveCamera && z.h.version>=2 && quality.drawDistance > tt::render::baseQuality().drawDistance)
            for (uint32_t i=0;i<z.h.chunks;++i)
                if (z.chunks[i].numVis && inView(z.chunks[i], z.camEye, fwd, right, up, quality.drawDistance, z.halfFovV))
                    want(static_cast<uint16_t>(i));
        z.extraDirty=false;
        z.numOrder=count;
        // No camera: nearest the feet, and the draw cap covers the whole cell (host tests).
        // With a camera: the cell underfoot, then in view, then closer, then more central.
        // The draw and triangle caps count only chunks this frame will submit.
        // Memory caps still cover the cell.
        const bool viewCap = z.haveCamera && z.h.version>=2;
        // Camera caps less the actor reserve (setFrameReserve); the no-camera cell keeps 130 / 150 / 15k.
        const uint32_t upCap = kDrawBudget - (viewCap ? z.reserveDraws : 0u);
        const uint32_t subCap = kSubmitDrawCap - (viewCap ? z.reserveDraws : 0u);
        const uint32_t triCap = kTriangleBudget - (viewCap ? z.reserveTris : 0u);
        uint8_t seenView[kMaxChunks] = {};
        float rankDot[kMaxChunks] = {};
        if (viewCap) {
            for (uint32_t j=0;j<count;++j) {
                const uint16_t id=z.order[j];
                const Chunk& chunk=z.chunks[id];
                const float cx=(chunk.min[0]+chunk.max[0])*0.5f;
                const float cy=(chunk.min[1]+chunk.max[1])*0.5f;
                const float cz=(chunk.min[2]+chunk.max[2])*0.5f;
                const float vx=cx-z.camEye.x, vy=cy-z.camEye.y, vz=cz-z.camEye.z;
                const float dist=sqrtf(vx*vx+vy*vy+vz*vz)+1e-3f;
                rankDot[id]=(vx*fwd.x+vy*fwd.y+vz*fwd.z)/dist;
                seenView[id]= id==static_cast<uint16_t>(next) || inView(chunk, z.camEye, fwd, right, up, quality.drawDistance, z.halfFovV);
            }
        }
        const float must2 = quality.lodMust * quality.lodMust;
        // Old lodNear (160) left Donald's Dock's far building on the coarse mesh.
        // Sign letters stay eligible out to twice that (320 Old / 520 New). They
        // still have to fit the retain cap; a later pass demotes a generic near
        // mesh when that is what is in the way.
        const float signR2 = (quality.lodNear * 2.0f) * (quality.lodNear * 2.0f);
        auto signFirst=[&](uint16_t id, bool viewed) {
            return z.letters[id] && viewed && distance2(feet, z.chunks[id]) <= signR2;
        };
        // Larger on screen first, then closer. The building the player is looking
        // at takes a near slot before a small prop that happens to be nearer.
        float rankSize[kMaxChunks] = {};
        const Vec3 rankEye = z.haveCamera ? z.camEye : feet;
        for (uint32_t j=0;j<count;++j) rankSize[z.order[j]]=screenRank(z.chunks[z.order[j]], rankEye);
        for (uint32_t j=1;j<count;++j) {
            const uint16_t id=z.order[j];
            uint32_t at=j;
            const uint16_t cellId = static_cast<uint16_t>(next);
            auto before=[&](uint16_t a, uint16_t b) {
                // The cell underfoot is drawn first, so a one-frame cap never drops the ground.
                if (a==cellId || b==cellId) return a==cellId && b!=cellId;
                if (viewCap && seenView[a]!=seenView[b]) return seenView[a]>seenView[b];
                // lodMust (Toon Hall, the ground under the toon) before a bigger
                // building farther along the street.
                const bool am = distance2(feet, z.chunks[a]) <= must2;
                const bool bm = distance2(feet, z.chunks[b]) <= must2;
                if (am!=bm) return am;
                if (rankSize[a]!=rankSize[b]) return rankSize[a]>rankSize[b];
                const float da=distance2(rankEye, z.chunks[a]);
                const float db=distance2(rankEye, z.chunks[b]);
                if (da!=db) return da<db;
                if (viewCap && rankDot[a]!=rankDot[b]) return rankDot[a]>rankDot[b];
                return a<b;
            };
            while (at>0 && before(id, z.order[at-1])) {
                z.order[at]=z.order[at-1]; --at;
            }
            z.order[at]=id;
        }
        memset(z.inCone, 0, sizeof(z.inCone));
        for (uint32_t j=0;j<count;++j) {
            const uint16_t id=z.order[j];
            z.inCone[id]= !viewCap || seenView[id];
        }
        if (viewCap) {
            for (uint32_t j=0;j<count;++j) {
                const uint16_t id=z.order[j];
                if (z.resident[id] && z.lod[id]==1 && z.choice[id]==0 && seenView[id])
                    z.inCone[id]=true;
            }
        }
        // v1 has one mesh, so the card waits for every in-cone chunk. v2 waits for
        // the distant prefix that covers most of the screen, walked by projected
        // area. Close chunks are gated separately: they read near directly and
        // should not expose an empty foreground when the distant reads finish.
        {
            const uint16_t cellId=static_cast<uint16_t>(next);
            auto closeChunk=[&](uint16_t id) {
                return id==cellId || distance2(feet, z.chunks[id])<=must2;
            };
            if (z.h.version<2) {
                for (uint32_t j=0;j<count;++j) if (z.inCone[z.order[j]]) z.card[z.order[j]]=true;
            } else {
                uint16_t ranked[kMaxChunks];
                uint32_t nrank=0;
                float total=0, largest=0;
                for (uint32_t j=0;j<count;++j) {
                    const uint16_t id=z.order[j];
                    if (!z.inCone[id]) continue;
                    if (closeChunk(id)) {
                        z.card[id]=true;
                        continue;
                    }
                    ranked[nrank++]=id;
                    const float c=rankSize[id]>0 ? rankSize[id] : 1e-6f;
                    total+=c;
                    if (rankSize[id]>largest) largest=rankSize[id];
                }
                for (uint32_t j=1;j<nrank;++j) {
                    const uint16_t id=ranked[j];
                    uint32_t at=j;
                    while (at>0 && rankSize[id]>rankSize[ranked[at-1]]) {
                        ranked[at]=ranked[at-1]; --at;
                    }
                    ranked[at]=id;
                }
                const float need=total*kCardCoverage;
                const float big=largest*kCardProminent;
                float acc=0;
                bool met=!(total>0);
                for (uint32_t j=0;j<nrank;++j) {
                    const uint16_t id=ranked[j];
                    const float c=rankSize[id]>0 ? rankSize[id] : 1e-6f;
                    const bool prominent=big>0 && c>=big;
                    if (met && !prominent) continue;
                    z.card[id]=true;
                    acc+=c;
                    if (acc>=need) met=true;
                }
            }
        }
        if (z.h.version>=2) {
            // Choice starts at the far mesh. A chunk inside the cone is never left
            // without that far mesh: draw() does not skip it. Near upgrades stop
            // at 130 draws and 15k triangles. The submitted set, far meshes
            // included, also stops at 150 draws (the file cap zone_test checks).
            // A resident near mesh inside lodMust stays (Toon Hall) up to that
            // 150, and only when its triangles fit too. lodKeep used to bypass
            // 130 for every nearby chunk and the dock view went past both caps.
            // With no camera the whole cell stays inside 15k tris and 150 draws.
            // Out-of-cone far textures are not part of this cap. Up to two signs,
            // ranked by letter-texel screen density, may demote the generic near
            // mesh that is actually blocking them. A big building with one decal
            // loses to the far sign whose batches are the letters.
            const uint64_t geomCap = z.retainGeom < kGeometryBudget ? z.retainGeom : kGeometryBudget;
            const uint64_t texCap = z.retainTex < kTextureBudget ? z.retainTex : kTextureBudget;
            const uint32_t drawCap = viewCap ? upCap : 150u;
            int signPick[2] = {-1, -1};
            float signScore[2] = {-1.0f, -1.0f};
            auto markNear=[&](uint16_t id) {
                z.choice[id]=0;
                z.plannedTick[id]=z.tick;
            };
            auto textDensity=[&](uint16_t id) {
                const uint32_t draws=z.chunks[id].draws ? z.chunks[id].draws : 1;
                const uint32_t letters=z.letterBatches[id] ? z.letterBatches[id] : 1;
                return rankSize[id] * static_cast<float>(letters) / static_cast<float>(draws);
            };
            for (uint32_t j=0;j<count;++j) {
                const uint16_t id=z.order[j];
                if (!z.inCone[id] || !signFirst(id, true)) continue;
                const float score=textDensity(id);
                if (signPick[0]<0 || score>signScore[0]) {
                    signPick[1]=signPick[0];
                    signScore[1]=signScore[0];
                    signPick[0]=static_cast<int>(id);
                    signScore[0]=score;
                } else if (signPick[1]<0 || score>signScore[1]) {
                    signPick[1]=static_cast<int>(id);
                    signScore[1]=score;
                }
            }
            // The densest sign may take a near slot in this walk. The second
            // sign is upgraded afterwards, only if it still fits, so a closer
            // building with one decal cannot spend the texture cap first.
            uint64_t viewDraws=0, viewTris=0;
            // Cost of the mesh that is actually on screen. A near upgrade that
            // is not resident yet still shows its far mesh. Booking the planned
            // near cost here cleared those fars and the street dropped to a
            // handful of draws while the near read was in flight.
            uint64_t liveDraws=0, liveTris=0;
            auto subLow=[&](uint64_t& acc, uint64_t low) {
                if (acc>=low) acc-=low; else acc=0;
            };
            auto addLive=[&](const Chunk& mesh) {
                liveDraws+=mesh.draws;
                liveTris+=mesh.tris;
            };
            // Out-of-cone far meshes leave the cap before any near upgrade is
            // tried. Subtracting them in walk order let a far chunk later in the
            // order block a near one 10 units away (TTC's Loopy Lane tunnel on Old
            // stayed half far at 4.3 of 4 MiB while the cone needed 3.3).
            for (uint32_t j=0;j<count;++j) {
                const uint16_t id=z.order[j];
                const bool nearResident=(z.resident[id] && z.lod[id]==0) || z.parked[id];
                if ((!viewCap || seenView[id]) || nearResident) continue;
                const Chunk low=modelInfo(z.chunks[id], 1);
                // want() already added this far mesh. It is not submitted and
                // makeRoom drops it when an in-cone sign needs the bytes.
                subLow(geom, low.geom);
                subLow(tex, low.tex);
            }
            // Far meshes of the in-cone chunks not walked yet. A near upgrade
            // must leave room for them: TTC's far view on New spent the 15k
            // triangles on near upgrades and dropped the far Loopy Lane tunnel
            // and the hills behind it, which sit last in the order.
            uint64_t restDraws=0, restTris=0;
            for (uint32_t j=0;j<count;++j) {
                const uint16_t id=z.order[j];
                if (viewCap && !seenView[id]) continue;
                const Chunk low=modelInfo(z.chunks[id], 1);
                restDraws+=low.draws; restTris+=low.tris;
            }
            // A chunk whose far mesh no longer fits the frame caps would vanish (Daisy
            // Gardens' hedge backdrop behind three big near chunks inside lodMust, which
            // keep their near mesh without reserving the rest). Before that, the near
            // chunks that took that lodMust shortcut (never the cell underfoot; farthest
            // first) step down to their far mesh. Other near upgrades already left room.
            bool mustOver[kMaxChunks]={};
            auto overCapDemote=[&](uint32_t upTo, uint16_t id, const Chunk& low) {
                if (!viewCap || !seenView[id]) return false;
                auto over=[&]() {
                    return viewTris+low.tris>triCap || viewDraws+low.draws>subCap;
                };
                if (!over()) return false;
                const uint16_t cellId=static_cast<uint16_t>(next);
                while (over()) {
                    int victim=-1;
                    float worst=-1.0f;
                    for (uint32_t k=0;k<upTo;++k) {
                        const uint16_t other=z.order[k];
                        if (other==cellId || !mustOver[other] || z.choice[other]!=0 || !z.inCone[other] || !seenView[other]) continue;
                        const Chunk& oh=z.chunks[other];
                        const Chunk ol=modelInfo(oh, 1);
                        if (!ol.size || ol.tris>=oh.tris) continue;
                        const float d=distance2(feet, oh);
                        if (d>worst) { worst=d; victim=static_cast<int>(other); }
                    }
                    if (victim<0) return false;
                    const Chunk& vh=z.chunks[victim];
                    const Chunk vl=modelInfo(vh, 1);
                    z.choice[victim]=1;
                    subLow(viewTris, vh.tris); viewTris+=vl.tris;
                    subLow(viewDraws, vh.draws); viewDraws+=vl.draws;
                    subLow(geom, vh.geom); geom+=vl.geom;
                    subLow(tex, vh.tex); tex+=vl.tex;
                }
                return true;
            };
            for (uint32_t j=0;j<count;++j) {
                const uint16_t id=z.order[j];
                const Chunk& high=z.chunks[id];
                const bool inThis=!viewCap || seenView[id];
                const bool nearResident=(z.resident[id] && z.lod[id]==0) || z.parked[id];
                const Chunk low=modelInfo(high, 1);
                if (inThis) { subLow(restDraws, low.draws); subLow(restTris, low.tris); }
                if (!inThis) {
                    if (nearResident) {
                        // Keep the near mesh, but age the pin from the last
                        // visible plan. A camera turn is not a new request.
                        z.choice[id]=0;
                        subLow(geom, low.geom); geom+=high.geom;
                        subLow(tex, low.tex); tex+=high.tex;
                    }
                    continue;
                }
                const float keep=nearResident ? quality.lodKeep : quality.lodNear;
                const bool within=distance2(feet, high)<=keep*keep;
                const bool mustNear=distance2(feet, high)<=must2;
                const bool signNear=signPick[0]>=0 && id==static_cast<uint16_t>(signPick[0]);
                const uint64_t g=geom>=low.geom ? geom-low.geom+high.geom : high.geom;
                const uint64_t t=tex>=low.tex ? tex-low.tex+high.tex : high.tex;
                const uint64_t tr=viewTris+high.tris, dr=viewDraws+high.draws;
                const bool memOk=g<=geomCap && t<=texCap;
                const uint64_t trR=tr+restTris, drR=dr+restDraws;
                const bool restOk=trR<=triCap && drR<=subCap;
                const bool countOk=restOk && dr<=drawCap;
                const bool fits=memOk && restOk && dr<=upCap;
                // lodMust may stay near only when BOTH the 150-draw file cap and
                // the 15k triangle cap still have room (Toon Hall). Draws alone
                // used to keep the near ring and a street settled at 154 draws
                // or 18k triangles. Everything else, including lodKeep, stops at 130.
                const bool underSubmit=mustNear ? tr<=triCap && dr<=subCap
                                                : trR<=triCap && drR<=subCap;
                const bool keepNear=nearResident && within && memOk && underSubmit &&
                                    (viewCap ? mustNear : countOk);
                if (keepNear || (fits && (within || nearResident || signNear))) {
                    mustOver[id]=keepNear && !restOk;
                    markNear(id);
                    geom=g; tex=t;
                    viewTris=tr; viewDraws=dr;
                    addLive(nearResident ? high : low);
                } else if (overCapDemote(j, id, low)) {
                    viewTris+=low.tris; viewDraws+=low.draws;
                    addLive(low);
                } else if (viewTris+low.tris>triCap || viewDraws+low.draws>subCap) {
                    // The planned total is over the cap. A mesh that is already
                    // published still fits in the live total: keep it in the cone
                    // until its replacement is the one on screen. makeRoom drops
                    // a chunk once inCone is cleared.
                    const bool onScreen=!viewCap || seenView[id];
                    const bool haveMesh=z.resident[id] || z.parked[id];
                    const uint8_t shown=z.resident[id] ? z.lod[id] : uint8_t{0};
                    const Chunk mesh=modelInfo(high, shown);
                    const bool shownFits=haveMesh && onScreen &&
                                         liveTris+mesh.tris<=triCap &&
                                         liveDraws+mesh.draws<=subCap;
                    if (shownFits) {
                        z.desired[id]=true;
                        z.inCone[id]=true;
                        if (shown==0) {
                            markNear(id);
                            geom=g; tex=t;
                            viewTris=tr; viewDraws=dr;
                        } else {
                            z.choice[id]=1;
                            viewTris+=low.tris; viewDraws+=low.draws;
                        }
                        addLive(mesh);
                    } else {
                        z.desired[id]=false;
                        z.inCone[id]=false;
                        z.card[id]=false;
                        subLow(geom, low.geom);
                        subLow(tex, low.tex);
                    }
                } else {
                    viewTris+=low.tris; viewDraws+=low.draws;
                    addLive(low);
                }
            }
            // Up to two on-screen signs may still be past lodNear. Demote only the
            // generic near meshes that are keeping those signs out of 130 draws
            // and the retain cap. A third letter chunk does not get this pass.
            const uint16_t cellId=static_cast<uint16_t>(next);
            auto moveCost=[&](uint64_t& acc, uint64_t from, uint64_t to) {
                if (acc>=from) acc=acc-from+to; else acc=to;
            };
            auto demoteNear=[&](uint16_t id) {
                const Chunk& high=z.chunks[id];
                const Chunk low=modelInfo(high, 1);
                z.choice[id]=1;
                moveCost(geom, high.geom, low.geom);
                moveCost(tex, high.tex, low.tex);
                moveCost(viewTris, high.tris, low.tris);
                moveCost(viewDraws, high.draws, low.draws);
            };
            for (int s=0;s<2;++s) {
                if (signPick[s]<0) continue;
                const uint16_t id=static_cast<uint16_t>(signPick[s]);
                if (!z.inCone[id] || z.choice[id]==0 || !signFirst(id, true)) continue;
                const Chunk& high=z.chunks[id];
                const Chunk low=modelInfo(high, 1);
                auto signFits=[&]() {
                    const uint64_t g=geom>=low.geom ? geom-low.geom+high.geom : high.geom;
                    const uint64_t t=tex>=low.tex ? tex-low.tex+high.tex : high.tex;
                    const uint64_t tr=viewTris>=low.tris ? viewTris-low.tris+high.tris : high.tris;
                    const uint64_t dr=viewDraws>=low.draws ? viewDraws-low.draws+high.draws : high.draws;
                    return g<=geomCap && t<=texCap && tr<=triCap && dr<=upCap;
                };
                while (!signFits()) {
                    int victim=-1;
                    float worstSize=0, worstDist=-1.0f;
                    for (uint32_t k=0;k<count;++k) {
                        const uint16_t other=z.order[k];
                        if (z.choice[other]!=0 || !z.inCone[other] || other==cellId) continue;
                        if (signFirst(other, true)) continue;
                        if (distance2(feet, z.chunks[other])<=must2) continue;
                        const float sz=rankSize[other];
                        const float dist=distance2(feet, z.chunks[other]);
                        if (victim<0 || sz<worstSize || (sz==worstSize && dist>worstDist)) {
                            victim=static_cast<int>(other); worstSize=sz; worstDist=dist;
                        }
                    }
                    if (victim<0) break;
                    demoteNear(static_cast<uint16_t>(victim));
                }
                if (!signFits()) continue;
                moveCost(geom, low.geom, high.geom);
                moveCost(tex, low.tex, high.tex);
                moveCost(viewTris, low.tris, high.tris);
                moveCost(viewDraws, low.draws, high.draws);
                markNear(id);
            }
            z.signNearId[0]=signPick[0];
            z.signNearId[1]=signPick[1];
        }
        // A pan can expose a playground grid tile in six frames. Hold
        // distant upgrades briefly so first coverage gets the loader.
        if (oneZone && viewCap && z.plannedCam &&
            fwd.x*z.planFwd.x+fwd.y*z.planFwd.y+fwd.z*z.planFwd.z<kCamTurnDot)
            z.turnTicks=6;
        z.lastPlan=feet;
        z.planDist=quality.drawDistance;
        z.planReserveDraws=z.reserveDraws;
        z.planReserveTris=z.reserveTris;
        z.plannedCam=z.haveCamera;
        if (z.haveCamera) { z.planEye=z.camEye; z.planFwd=fwd; z.planHalfFovV=z.halfFovV; }
        z.planned=true;
        error_[0]=0;
        const uint16_t previous=currentZone();
        z.cell=next;
        if (callback && (previous!=currentZone() || extrasChanged)) {
            uint16_t zones[kMaxChunks+1];
            const int count=visibleZones(zones,kMaxChunks+1);
            callback(user,currentZone(),zones,count);
        }
    }
    if (!z.planned) return true;
    if (z.retryCountdown>0 && --z.retryCountdown==0) memset(z.failed,0,sizeof(z.failed));
    ++z.tick;
    for (uint32_t j=0;j<z.numOrder;++j)
        if (z.inCone[z.order[j]]) z.seenAt[z.order[j]]=z.tick;
    for (uint32_t j=0;j<z.numWarm;++j) if (z.warm[z.warmOrder[j]]) z.seenAt[z.warmOrder[j]]=z.tick;
    bool synced=false;
    auto sync=[&]() {
#ifdef __3DS__
        if (!synced) ::tt::gpu::frameSync(); // the last frame may still read what we free
#endif
        synced=true;
    };
#ifdef __3DS__
    // Free a mesh of chunk i. One the GPU may still read waits for the next
    // frameFence in the retire list; a battle camera cut used to evict the
    // last view's chunks here with a frameSync, a 67 ms frame each time.
    auto drop=[&](render::Model& m, uint32_t i) {
        if (!m.loaded()) return;
        if (synced || (z.deferRetirement && !z.submitted[i])) { m.unload(); return; }
        if (z.deferRetirement && z.retiredCount < Impl::kRetireSlots) {
            z.retiredBytes+=m.linearBytes();
            z.retired[z.retiredCount++].swap(m);
            return;
        }
        sync();
        m.unload();
    };
#endif
    auto recompute=[&]() { recountZone(z); };
    z.inflightGeom=0;
    z.inflightTex=0;
#ifdef __3DS__
    // An orbit can bring a missing mesh into view behind a long detail
    // upload. Spend the same budget on first coverage before replacements.
    {
        uint32_t budget=kUploadBudgetUs;
        bool nearDone=false;
        for (int pass=0; pass<2 && budget; ++pass) for (auto& j:z.jobs) {
            if (j.state!=Impl::Uploading || !budget) continue;
            const bool missing=z.inCone[j.chunk] && !z.resident[j.chunk];
            if (missing!=(pass==0)) continue;
            // One near mesh finishes its upload per frame. Far meshes are the
            // card's payload and are not held back, but a slice still stops
            // when the clock does not move: Azahar's tick stays put across a
            // memcpy, and one pump used to upload a whole near mesh.
            if (j.lod==0 && nearDone) continue;
            const uint64_t t0=svcGetSystemTick();
            const auto result=j.staging.pump(j.model, budget);
            const uint32_t used=static_cast<uint32_t>((svcGetSystemTick()-t0)/(SYSCLOCK_ARM11/1000000));
            if (used>=budget || (result==render::ModelStaging::Result::Pending && used==0)) budget=0;
            else budget-=used;
            if (result==render::ModelStaging::Result::Complete) {
                j.state=Impl::Done;
                if (j.lod==0) nearDone=true;
            } else if (result==render::ModelStaging::Result::Error) j.state=Impl::Failed;
        }
    }
    int nearPub=0;
    int pubDone=0;
    for (auto& j:z.jobs) {
        LightLock_Lock(&z.lock);
        const Impl::JobState st=j.state;
        LightLock_Unlock(&z.lock);
        if (st==Impl::Done || st==Impl::Failed) {
            const uint16_t id=j.chunk;
            // A warm-ring chunk is not in the cone, so `desired` is false. Keeping
            // the upload is what lets warming() finish. An in-cone demotion is
            // desired at lod 1 and replaces the near mesh; a far upload over a
            // near mesh we are still keeping is thrown away.
            const bool plan=z.desired[id] && z.choice[id]==j.lod;
            const bool warmKeep=!z.desired[id] && z.warm[id] && z.warmLod[id]==j.lod;
            const bool nearHeld=(z.resident[id] && z.lod[id]==0) || z.parked[id];
            const bool cardKeep=keepCardFar(j.lod, z.desired[id], z.inCone[id], nearHeld);
            const bool take=st==Impl::Done && (plan || warmKeep || cardKeep);
            // A second near swap waits until the next frame. Leaving the job
            // Done keeps its bytes in the budget so the next queue does not
            // load on top of a mesh we are about to publish.
            if (take && j.lod==0 && nearPub>0) {
                const Chunk d=modelInfo(z.chunks[id], j.lod);
                z.inflightGeom+=d.geom; z.inflightTex+=d.tex;
                continue;
            }
            if (take && j.lod==0) ++nearPub;
            if (take && pubDone>=kMaxPublishPerUpdate) {
                const Chunk d=modelInfo(z.chunks[id], j.lod);
                z.inflightGeom+=d.geom; z.inflightTex+=d.tex;
                continue;
            }
            if (take) {
                ++pubDone;
                // First publication has nothing to free. On replacement keep
                // the old allocation alive until FrameBegin instead of waiting
                // a second 30 Hz interval here. Other frame owners still sync.
                if (z.parked[id] && j.lod==0) {
                    drop(z.parkedModels[id], id);
                    z.parked[id]=false;
                }
                if (z.models[id].loaded()) {
                    if (z.deferRetirement && !synced && z.retiredCount < Impl::kRetireSlots) {
                        const Chunk old=modelInfo(z.chunks[id], z.lod[id]);
                        z.inflightGeom+=old.geom;
                        z.inflightTex+=old.tex;
                        z.retired[z.retiredCount++].swap(z.models[id]);
                    } else sync();
                }
                z.models[id].swap(j.model);
                if (!tt::render::activeQuality().new3ds &&
                    (static_cast<int>(id)==z.signNearId[0] || static_cast<int>(id)==z.signNearId[1]))
                    z.models[id].setSignLodBias(-1.0f);
                z.resident[id]=true; z.lod[id]=j.lod; z.keepHigh[id]=false;
                if (j.lod==0) z.parked[id]=false;
            } else if (st==Impl::Done && j.lod==1 && nearHeld) {
                z.keepHigh[id]=false; // the near mesh stays; this far upload is not the plan
            } else if (st==Impl::Failed && (plan || warmKeep || cardKeep)) {
                z.failed[id]=true; z.keepHigh[id]=false;
                z.retryCountdown=30;
                fail("zone: chunk load failed; retried on the next plan");
            } else z.keepHigh[id]=false;
            j.model.unload();
            j.staging.reset();
            LightLock_Lock(&z.lock);
            j.state=Impl::Free;
            LightLock_Unlock(&z.lock);
        } else if (st!=Impl::Free) {
            const Chunk d=modelInfo(z.chunks[j.chunk],j.lod);
            z.inflightGeom+=d.geom; z.inflightTex+=d.tex;
        }
    }
#else
    for (auto& j:z.hostJobs) if (j.used) {
        const Chunk d=modelInfo(z.chunks[j.chunk],j.lod);
        z.inflightGeom+=d.geom; z.inflightTex+=d.tex;
    }
#endif
    auto restoreHigh=[&](uint32_t i) {
        if (!z.parked[i]) return;
#ifdef __3DS__
        z.models[i].swap(z.parkedModels[i]);
        drop(z.parkedModels[i], i);
#else
        sync();
#endif
        z.parked[i]=false; z.resident[i]=true; z.lod[i]=0; z.keepHigh[i]=false;
    };
    for (uint32_t j=0;j<z.numOrder;++j) if (z.choice[z.order[j]]==0) restoreHigh(z.order[j]);
    for (uint32_t j=0;j<z.numWarm;++j)
        if (z.warm[z.warmOrder[j]] && z.warmLod[z.warmOrder[j]]==0) restoreHigh(z.warmOrder[j]);
    recompute();
    // A mesh draw() can submit this frame. makeRoom and the headroom loop must
    // not drop it to free bytes for a read whose replacement is not published yet.
    const float shownDist=tt::render::activeQuality().drawDistance;
    auto meshShown=[&](uint32_t i) {
        if (!(z.resident[i] || z.parked[i])) return false;
        if (z.keepHigh[i]) return true; // the replacement is not published yet
        if (static_cast<int>(i)==z.cell) return true;
        if (z.inCone[i]) return true; // the plan is still drawing this mesh
        if (!z.haveCamera) return z.desired[i];
        return inView(z.chunks[i], z.camEye, fwd, right, up, shownDist, z.halfFovV);
    };
    auto readInFlight=[&](uint16_t i, int* otherLod) {
        *otherLod=-1;
#ifdef __3DS__
        for (auto& job:z.jobs) if (job.state!=Impl::Free && job.chunk==i) {
            *otherLod=job.lod;
            return true;
        }
#else
        for (auto& job:z.hostJobs) if (job.used && job.chunk==i) {
            *otherLod=job.lod;
            return true;
        }
#endif
        return false;
    };
    constexpr uint32_t kPlanPinTicks = 60; // ~2 s at 30 Hz
    auto planPinned=[&](uint32_t i) {
        if (z.h.version<2 || !z.desired[i] || z.choice[i]!=0) return false;
        int inflightLod=-1;
        if (readInFlight(static_cast<uint16_t>(i), &inflightLod)) return true;
        return z.tick - z.plannedTick[i] < kPlanPinTicks;
    };
    // A completed empty LOD is a marker, not a GPU allocation. Evicting
    // it freed nothing and requeued a frameSync every tick at Loopy HQ.
    auto canFree=[&](uint32_t i) {
        return z.parked[i] || (z.resident[i] && modelInfo(z.chunks[i],z.lod[i]).size);
    };
    // Drop the oldest hidden chunk, then a parked high mesh, until `add` fits.
    // `protect` is never evicted. A mesh that is in view is never evicted: its
    // replacement has to be uploaded and published first (swap in the job loop).
    // `planEvict` false: a culled or warm read never evicts another desired chunk (rank 1/4),
    // or two culled plan chunks would evict each other on every upload.
    auto makeRoom=[&](uint64_t addG,uint64_t addT,uint64_t dropG,uint64_t dropT,int protect,bool forDesired,bool planEvict=true) {
        auto over=[&]() {
            uint64_t g=z.geom+z.inflightGeom+addG, t=z.tex+z.inflightTex+addT;
            if (g>=dropG) g-=dropG; else g=0;
            if (t>=dropT) t-=dropT; else t=0;
            return g>z.retainGeom || t>z.retainTex;
        };
        while (over()) {
            int best=-1, rank=99;
            uint32_t seen=~uint32_t{0};
            for (uint32_t i=0;i<z.h.chunks;++i) {
                if (static_cast<int>(i)==protect) continue;
                if (!canFree(i)) continue;
                if (meshShown(i)) continue;
                if (z.resident[i] && coverMesh(z, i)) continue;
                if (planPinned(i)) continue;
                int inflight=-1;
                if (readInFlight(static_cast<uint16_t>(i), &inflight)) continue;
                const bool warmHold=z.preload && z.warm[i];
                int r=-1;
                if (!z.desired[i] && !warmHold && (z.resident[i] || z.parked[i])) r=0;
                else if (planEvict && z.h.version>=2 && z.desired[i] && !z.inCone[i] && !warmHold &&
                         (z.resident[i] || z.parked[i])) r=1;
                else if (!z.desired[i] && !warmHold && z.parked[i]) r=2;
                // forDesired used to evict warm holds here, which dropped a chunk the
                // warm loop then queued again. Rank 0 already covers a hidden chunk
                // once preload ends and warmHold is false.
                else if (forDesired && !z.desired[i] && !warmHold && (z.resident[i] || z.parked[i])) r=3;
                else if (planEvict && forDesired && z.desired[i] && !z.inCone[i] && !warmHold && z.parked[i]) r=4;
                if (r<0) continue;
                if (r<rank || (r==rank && z.seenAt[i]<seen)) { best=static_cast<int>(i); rank=r; seen=z.seenAt[i]; }
            }
            if (best<0) return false;
            const uint32_t i=static_cast<uint32_t>(best);
            const bool dropAll=rank==0 || rank==1 || rank==3;
#ifdef __3DS__
            if (dropAll) {
                drop(z.models[i], i); drop(z.parkedModels[i], i);
                z.resident[i]=false; z.parked[i]=false; z.keepHigh[i]=false;
            } else {
                drop(z.parkedModels[i], i); z.parked[i]=false;
            }
#else
            if (dropAll) { z.resident[i]=false; z.parked[i]=false; z.keepHigh[i]=false; }
            else z.parked[i]=false;
#endif
            if (rank==1) z.choice[i]=1; // the near mesh no longer fits; the far mesh may load
            recompute();
        }
        return true;
    };
    // 1 = resident or queued, 0 = loader busy, 2 = another lod of this chunk is
    // already in flight (do not start a second read), -1 = retain refused it.
    auto queueLoad=[&](uint16_t i,uint8_t lod,bool detail) -> int {
        if (z.failed[i]) return -1;
        int inflightLod=-1;
        if (readInFlight(i, &inflightLod)) return inflightLod==static_cast<int>(lod) ? 1 : 2;
        if (z.resident[i] && z.lod[i]==lod && !z.keepHigh[i]) return 1;
        // A resident near mesh stays on screen. An in-cone demotion (choice is
        // the far mesh) may queue the far read, but the shown mesh is not
        // unloaded until that read is published. Culled chunks are not demoted.
        const bool demote=lod==1 && z.desired[i] && z.inCone[i] && z.choice[i]==1;
        if (((z.resident[i] && z.lod[i]==0) || z.parked[i]) && !demote) return 1;
        if (meshShown(i) && (z.resident[i] || z.parked[i]) && z.lod[i]!=lod) z.keepHigh[i]=true;
#ifdef __3DS__
        for (auto& job:z.jobs) if (job.state!=Impl::Free && job.chunk==i && job.lod==lod) return 1;
#else
        for (auto& job:z.hostJobs) if (job.used && job.chunk==i && job.lod==lod) return 1;
#endif
        // Paused (leaving): only a chunk in view with nothing on screen still reads, so a
        // departure camera never shows a hole; upgrades and the warm ring wait (as if busy).
        if (z.paused && !(z.desired[i] && z.inCone[i] && !meshShown(i))) return 0;
        const Chunk d=modelInfo(z.chunks[i],lod);
        if (!d.size) {
            // An empty lod is not a mesh we can swap in. Blanking the chunk
            // here is the hole in the street while near reads are in flight.
            if (meshShown(i) && z.resident[i]) {
                z.keepHigh[i]=false;
                if (z.lod[i]!=lod) z.choice[i]=z.lod[i];
                return 1;
            }
#ifdef __3DS__
            if (!z.keepHigh[i]) drop(z.models[i], i);
#else
            if (canFree(i)) sync();
#endif
            z.resident[i]=true; z.lod[i]=lod;
            recompute();
            return 1;
        }
        const bool keep=z.keepHigh[i] && z.resident[i];
        const Chunk cur=z.resident[i] ? modelInfo(z.chunks[i],z.lod[i]) : Chunk{};
        const uint64_t dropG=z.resident[i] && !keep ? cur.geom : 0;
        const uint64_t dropT=z.resident[i] && !keep ? cur.tex : 0;
        // The cone always loads, even when hidden chunks already fill the retain
        // cap. Warm and other non-cone reads only fill what is left, and on device
        // they also stop when linear free would fall under 12 MB.
        const bool essential=z.desired[i] && z.inCone[i];
        const bool cover=z.h.version>=2 && lod==1 && z.desired[i] && !z.inCone[i] && z.choice[i]==1 &&
                         !z.resident[i] && !z.parked[i];
        const bool fit=cover ? z.coverGeom+d.geom<=coverCap(z.retainGeom,kGeometryBudget,kCoverGeom) &&
                               z.coverTex+d.tex<=coverCap(z.retainTex,kTextureBudget,kCoverTex)
                             : makeRoom(d.geom,d.tex,dropG,dropT,static_cast<int>(i),true,essential);
        if (!essential && !fit) return -1;
#ifdef __3DS__
        if (!essential) {
            const uint64_t free=uint64_t{linearSpaceFree()}+z.retiredBytes;
            const uint32_t floor=lod==1 && z.desired[i] ? kFarHeadroom : kLinearHeadroom;
            const uint64_t need=uint64_t{floor}+z.inflightGeom+z.inflightTex+d.geom+d.tex;
            if (free<need) return -1;
        }
        bool queued=false;
        Impl::Job* slot=nullptr;
        for (auto& job:z.jobs) {
            if (job.state!=Impl::Free && job.chunk==i && job.lod==lod) queued=true;
            if (job.state==Impl::Free && !slot) slot=&job;
        }
        if (queued) return 1;
        if (!slot) return 0;
        if (detail && lod==0 && !z.keepHigh[i]) ++z.detailReloads;
        ++z.loadsQueued;
        z.inflightGeom+=d.geom; z.inflightTex+=d.tex;
        LightLock_Lock(&z.lock);
        slot->chunk=i; slot->lod=lod; slot->seq=z.jobSeq++; slot->state=Impl::Queued;
        LightLock_Unlock(&z.lock);
        LightEvent_Signal(&z.wake);
#else
        bool queued=false;
        Impl::HostJob* slot=nullptr;
        for (auto& job:z.hostJobs) {
            if (job.used && job.chunk==i && job.lod==lod) queued=true;
            if (!job.used && !slot) slot=&job;
        }
        if (queued) return 1;
        if (!slot) return 0;
        if (detail && lod==0 && !z.keepHigh[i]) ++z.detailReloads;
        ++z.loadsQueued;
        z.inflightGeom+=d.geom; z.inflightTex+=d.tex;
        slot->used=true; slot->chunk=i; slot->lod=lod;
        (void)keep;
#endif
        return 1;
    };
    recompute();
    makeRoom(0,0,0,0,-1,false); // hidden chunks leave; a mesh in view stays
    // The card's far reads take loader slots first, so the card is not stuck
    // behind a 500 KB near mesh. The cell and anything inside lodMust then read
    // near directly (no far pass). Distant chunks still read far first, and only
    // one of those near upgrades is started per frame. The warm ring waits
    // until the card is down and the cone is at its chosen LOD.
    auto queueOne=[&](uint16_t i, uint8_t lod, bool detail) -> bool {
        const int q=queueLoad(i, lod, detail);
        // -1 is a non-cone read that did not fit. The cone keeps streaming.
        // 2 is a different lod already in flight: leave the slots for other chunks.
        if (q<0) return false;
        if (q==2) return true;
        return q!=0;
    };
    const float must2=tt::render::activeQuality().lodMust*tt::render::activeQuality().lodMust;
    auto directNear=[&](uint16_t i) {
        // Streets read close details directly. Far substitutes stay up
        // until the full detail mesh publishes.
        if (z.h.version<2 || z.choice[i]!=0) return false;
        if (static_cast<int>(i)==z.cell) return true;
        // In a playground the camera can sweep several large grid chunks
        // into view at once. Fill them with small far meshes before detail.
        return (!oneZone || !z.chunks[i].lowSize) && distance2(feet, z.chunks[i])<=must2;
    };
    bool slots=true;
    bool queuedNear=false;
    auto consider=[&](uint16_t i, int pass) -> bool {
        if (!z.desired[i] || !z.inCone[i] || z.failed[i]) return true;
        const bool direct=directNear(i);
        if (pass==0) {
            if (!z.card[i] || direct || z.resident[i]) return true;
            const uint8_t gate=z.h.version>=2 ? uint8_t{1} : z.choice[i];
            return queueOne(i, gate, gate==0);
        }
        if (pass==1) {
            if (!direct || (z.resident[i] && z.lod[i]==z.choice[i])) return true;
            // Already showing the far mesh: the near read replaces it on publish.
            return queueOne(i, 0, true);
        }
        if (direct) return true;
        if (pass==2 && !z.resident[i]) {
            const uint8_t gate=z.h.version>=2 ? uint8_t{1} : z.choice[i];
            if (!queueOne(i, gate, gate==0)) return false;
        }
        if (pass==2) return true;
        // An empty far mesh is marked resident inside queueLoad, so this chunk's
        // near read can start in the same update.
        if (z.h.version<2 || !z.resident[i] || z.lod[i]==z.choice[i]) return true;
        if (z.turnTicks && z.choice[i]==0 && z.chunks[i].lowSize && distance2(feet,z.chunks[i])>must2) return true;
        if (z.choice[i]==0 && queuedNear) return true;
        const uint32_t before=z.loadsQueued;
        if (!queueOne(i, z.choice[i], true)) return false;
        if (z.choice[i]==0 && z.loadsQueued!=before) queuedNear=true;
        return true;
    };
    for (int pass=0; pass<4 && slots; ++pass) {
        for (uint32_t j=0; slots && j<z.numOrder; ++j) slots=consider(z.order[j], pass);
    }
    if (z.turnTicks) --z.turnTicks;
    // Culled chunks and the warm ring wait until the cone is at its chosen LOD.
    // Starting them earlier took loader slots the near meshes still needed.
    if (slots && !cardPending() && !loading()) {
        for (uint32_t j=0; slots && j<z.numOrder; ++j) {
            const uint16_t i=z.order[j];
            if (!z.desired[i] || z.inCone[i] || z.failed[i] || (z.resident[i] && z.lod[i]==z.choice[i])) continue;
            const int q=queueLoad(i, z.choice[i], true);
            if (q<0) continue; // this culled chunk does not fit; a smaller one still might
            if (q==0) { slots=false; break; }
        }
        for (uint32_t j=0; slots && j<z.numWarm && z.preload; ++j) {
            const uint16_t i=z.warmOrder[j];
            if (!z.warm[i] || z.failed[i]) continue;
            if (z.resident[i] && (z.lod[i]==z.warmLod[i] || (z.warmLod[i]==1 && z.lod[i]==0))) continue;
            // The ring only fills free retain space. Evicting for it made a warm chunk and a
            // culled plan chunk evict each other forever, so loading() never went false.
            const Chunk wd=modelInfo(z.chunks[i],z.warmLod[i]);
            if (z.geom+z.inflightGeom+wd.geom>z.retainGeom || z.tex+z.inflightTex+wd.tex>z.retainTex) { z.warm[i]=false; continue; }
            const int q=queueLoad(i,z.warmLod[i],true);
            if (q<0) z.warm[i]=false;
            if (q==0) break;
        }
    }
    makeRoom(0,0,0,0,-1,true); // LRU only once the retain budget is actually full
    recompute();
    if (z.preload) {
        bool pending=false;
        for (uint32_t j=0;j<z.numWarm;++j) {
            const uint16_t i=z.warmOrder[j];
            if (!z.warm[i] || z.failed[i]) continue;
            const bool have=z.resident[i] && (z.lod[i]==z.warmLod[i] || (z.warmLod[i]==1 && z.lod[i]==0));
            if (!have && !(z.parked[i] && z.warmLod[i]==0)) pending=true;
        }
        if (!pending) z.preload=false;
    }
#ifdef __3DS__
    // Hidden and warm chunks leave until the Old 3DS linear heap has 12 MB free.
    // In-cone chunks stay: that is the scenery the frame has to draw. Clearing
    // warm[] stops the ring from queuing the same chunk again next frame.
    // Visible-set far substitutes go last, and only under kFarHeadroom.
    auto evictOne=[&](bool dropWarm, bool dropFar) {
        int best=-1;
        uint32_t seen=~uint32_t{0};
        for (uint32_t i=0;i<z.h.chunks;++i) {
            if ((z.desired[i] && z.inCone[i]) || meshShown(i) || planPinned(i)) continue;
            if (!dropFar && z.resident[i] && coverMesh(z, i)) continue;
            if (!dropWarm && z.preload && z.warm[i]) continue;
            if (!canFree(i)) continue;
            bool busy=false;
            for (auto& j:z.jobs) if (j.state!=Impl::Free && j.chunk==i) busy=true;
            if (busy) continue;
            if (z.seenAt[i]<seen) { best=static_cast<int>(i); seen=z.seenAt[i]; }
        }
        if (best<0) return false;
        const uint32_t i=static_cast<uint32_t>(best);
        drop(z.models[i], i); drop(z.parkedModels[i], i);
        z.resident[i]=false; z.parked[i]=false; z.keepHigh[i]=false;
        z.warm[i]=false;
        recompute();
        return true;
    };
    // Retired meshes are freed at the next frameFence, before these reads upload.
    auto linearFree=[&]() { return uint64_t{linearSpaceFree()}+z.retiredBytes; };
    while (linearFree()<kLinearHeadroom) {
        if (evictOne(false,false)) continue;
        if (evictOne(true,false)) continue;
        if (linearFree()<kFarHeadroom && (evictOne(false,true) || evictOne(true,true))) continue;
        break;
    }
#endif
    return true;
}
void Zone::pauseReads(bool on) {
    if (!impl_ || impl_->paused==on) return;
    impl_->paused=on;
#ifdef __3DS__
    if (!on) return;
    // Reads not yet started are dropped; update() recounts the in-flight bytes each frame.
    LightLock_Lock(&impl_->lock);
    for (auto& j:impl_->jobs) if (j.state==Impl::Queued) j.state=Impl::Free;
    LightLock_Unlock(&impl_->lock);
#endif
}

bool Zone::loading() const {
    if (impl_ && impl_->modelsPending) return true;
    if (!impl_ || !impl_->planned) return false;
    for (uint32_t j=0;j<impl_->numOrder;++j) {
        const uint16_t i=impl_->order[j];
        if (!impl_->inCone[i]) continue; // culled plan chunks fill in behind the card
        if (!impl_->failed[i] && !(impl_->resident[i] && impl_->lod[i]==impl_->choice[i])) return true;
    }
    return false;
}
bool Zone::cardPending() const {
    // v2 drops the card once the chunks covering most of the screen have a mesh
    // (the far one, or the near one if it was already resident). The tail of the
    // cone, and every near upgrade, stays in loading() and streams after
    // Place::streamReady. v1 has one mesh, so the card set is the whole cone.
    if (impl_ && impl_->modelsPending) return true;
    if (!impl_ || !impl_->planned) return false;
    for (uint32_t j=0;j<impl_->numOrder;++j) {
        const uint16_t i=impl_->order[j];
        if (!impl_->card[i] || !impl_->desired[i] || !impl_->inCone[i] || impl_->failed[i]) continue;
        if (!impl_->resident[i]) return true;
    }
    return false;
}
void Zone::setCamera(const Vec3& eye, const Vec3& target, float fovYDeg) {
    if (!impl_) return;
    if (!std::isfinite(eye.x) || !std::isfinite(eye.y) || !std::isfinite(eye.z) ||
        !std::isfinite(target.x) || !std::isfinite(target.y) || !std::isfinite(target.z)) return;
    impl_->camEye=eye;
    impl_->camTarget=target;
    impl_->halfFovV=std::isfinite(fovYDeg) && fovYDeg>1.0f && fovYDeg<170.0f
        ? fovYDeg*0.5f*3.14159265f/180.0f : kHalfFovV;
    impl_->haveCamera=true;
}
void Zone::finishLoading(const Vec3& feet,CellChanged callback,void* user) {
    for (int guard=0; guard<3000 && impl_; ++guard) {
        update(feet,callback,user);
#ifndef __3DS__
        completeLoads(); // the device loader finishes inside update(); host tests publish here
#endif
        if (!loading()) return;
#ifdef __3DS__
        svcSleepThread(2 * 1000000LL); // let the loader thread run
#endif
    }
}
void Zone::setFrameReserve(uint32_t draws,uint32_t tris) {
    if (!impl_) return;
    // Keep at least 50 draws / 5k triangles for the zone itself.
    impl_->reserveDraws=draws<kDrawBudget-50u ? draws : kDrawBudget-50u;
    impl_->reserveTris=tris<kTriangleBudget-5000u ? tris : kTriangleBudget-5000u;
}
void Zone::setRetainBudget(uint32_t geomBytes,uint32_t texBytes) {
    if (!impl_ || !geomBytes || !texBytes) return;
    impl_->retainGeom=geomBytes;
    impl_->retainTex=texBytes;
}
void Zone::warmAround(const Vec3& feet,float radius) {
    if (impl_ && impl_->modelsPending && radius>0) { // update() applies it after the first plan
        impl_->warmDeferred=true;
        impl_->warmFeet=feet;
        impl_->warmRadius=radius;
        return;
    }
    if (!impl_ || !impl_->planned || !(radius>0)) return;
    Impl& z=*impl_;
    z.numWarm=0;
    memset(z.warm,0,sizeof(z.warm));
    z.preload=true;
    const float r2=radius*radius;
    const tt::render::Quality& quality=tt::render::activeQuality();
    uint16_t ids[kMaxChunks];
    uint32_t n=0;
    for (uint32_t i=0;i<z.h.chunks;++i) {
        if (z.desired[i]) continue;
        if (distance2(feet,z.chunks[i])>r2) continue;
        ids[n++]=static_cast<uint16_t>(i);
    }
    for (uint32_t j=1;j<n;++j) {
        const uint16_t id=ids[j];
        const float dist=distance2(feet,z.chunks[id]);
        uint32_t at=j;
        while (at>0 && distance2(feet,z.chunks[ids[at-1]])>dist) { ids[at]=ids[at-1]; --at; }
        ids[at]=id;
    }
    uint64_t g=z.geom+z.inflightGeom, t=z.tex+z.inflightTex;
    for (uint32_t j=0;j<n;++j) {
        const uint16_t id=ids[j];
        uint8_t lod=0;
        if (z.h.version>=2 && distance2(feet,z.chunks[id])>quality.lodNear*quality.lodNear) lod=1;
        const Chunk d=modelInfo(z.chunks[id],lod);
        if (g+d.geom>z.retainGeom || t+d.tex>z.retainTex) continue;
        z.warm[id]=true;
        z.warmLod[id]=lod;
        z.warmOrder[z.numWarm++]=id;
        g+=d.geom; t+=d.tex;
    }
}
bool Zone::warming() const {
    if (!impl_ || !impl_->preload) return false;
    for (uint32_t j=0;j<impl_->numWarm;++j) {
        const uint16_t i=impl_->warmOrder[j];
        if (!impl_->warm[i] || impl_->failed[i]) continue;
        const bool have=impl_->resident[i] && (impl_->lod[i]==impl_->warmLod[i] ||
                         (impl_->warmLod[i]==1 && impl_->lod[i]==0));
        if (!have && !(impl_->parked[i] && impl_->warmLod[i]==0)) return true;
    }
    return false;
}
bool Zone::highParked(int index) const {
    return impl_ && index>=0 && index<numChunks() && impl_->parked[index];
}
uint32_t Zone::loadsQueued() const { return impl_ ? impl_->loadsQueued : 0; }
uint32_t Zone::detailReloads() const { return impl_ ? impl_->detailReloads : 0; }
int Zone::completeLoads() {
#ifdef __3DS__
    return 0;
#else
    if (!impl_) return 0;
    Impl& z=*impl_;
    int n=0;
    int nearPub=0;
    int pubDone=0;
    for (auto& j:z.hostJobs) {
        if (!j.used) continue;
        const uint16_t id=j.chunk;
        const bool plan=z.desired[id] && z.choice[id]==j.lod;
        const bool warmKeep=!z.desired[id] && z.warm[id] && z.warmLod[id]==j.lod;
        const bool nearHeld=(z.resident[id] && z.lod[id]==0) || z.parked[id];
        const bool cardKeep=keepCardFar(j.lod, z.desired[id], z.inCone[id], nearHeld);
        const bool take=plan || warmKeep || cardKeep;
        if (take && j.lod==0 && nearPub>0) continue;
        if (take && pubDone>=kMaxPublishPerUpdate) continue;
        if (take && j.lod==0) ++nearPub;
        if (plan || warmKeep || cardKeep) {
            if (take) ++pubDone;
            z.resident[id]=true; z.lod[id]=j.lod; z.keepHigh[id]=false;
            if (j.lod==0) z.parked[id]=false;
        } else if (j.lod==1 && nearHeld) {
            z.keepHigh[id]=false;
        } else z.keepHigh[id]=false;
        j.used=false;
        ++n;
    }
    if (n) recountZone(z);
    return n;
#endif
}
void Zone::draw(render::Renderer& renderer,const Vec3& eye,float distance,const float* placement) {
    if (!impl_ || distance<=0) return;
#ifdef __3DS__
    C3D_Mtx identity;
    Mtx_Identity(&identity);
    if (placement) {
        for (int r=0;r<3;++r) {
            identity.r[r].x=placement[r]; identity.r[r].y=placement[3+r];
            identity.r[r].z=placement[6+r]; identity.r[r].w=placement[9+r];
        }
    }
#else
    (void)placement;
#endif
    Impl& z=*impl_;
    Vec3 fwd{}, right{}, up{};
    const bool cap=z.haveCamera;
    if (cap) cameraBasis(eye, z.camTarget, fwd, right, up);
    const bool reserve=cap && z.h.version>=2; // the same caps the plan used (setFrameReserve)
    const uint32_t subCap=kSubmitDrawCap-(reserve ? z.reserveDraws : 0u);
    const uint32_t triCap=kTriangleBudget-(reserve ? z.reserveTris : 0u);
    bool seen[kMaxChunks]={};
    uint32_t usedDraws=0, usedTris=0;
    auto viewedDraw=[&](uint32_t i) -> bool {
        if (i>=z.h.chunks || !z.resident[i] || z.parked[i]) return false;
        const Chunk mesh=modelInfo(z.chunks[i], z.lod[i]);
        if (!mesh.size || distance2(eye, z.chunks[i])>distance*distance) return false;
        const bool viewed=static_cast<int>(i)==z.cell || inView(z.chunks[i], eye, fwd, right, up, distance, z.halfFovV);
        if (!viewed) return false;
        if (cap && z.h.version>=2 && static_cast<int>(i)!=z.cell && !z.inCone[i] && z.lod[i]!=1) return false;
        // Only the cell's visible set draws (Street.doEnterZone shows just the vis list).
        // A warm-ring or previous-cell far mesh that happens to be in view stays hidden:
        // Old 3DS showed a house floating over Silly Street's fence that New had evicted.
        if (static_cast<int>(i)!=z.cell && !z.desired[i]) return false;
        return true;
    };
    // Opaque and alpha-test batches of every admitted chunk first, blended ones
    // after (setBlendPass). A sign split across two chunks lost its letters: they
    // are blended (no depth write) and the next chunk's opaque board covered them.
    uint16_t drawn[kMaxChunks];
    uint32_t ndrawn=0;
    auto submitId=[&](uint32_t i) {
        if (seen[i] || !viewedDraw(i)) return;
        seen[i]=true;
        const Chunk mesh=modelInfo(z.chunks[i], z.lod[i]);
        if (!admitFrame(usedDraws, usedTris, mesh.draws, mesh.tris, subCap, triCap)) return;
        z.drawnLast[i]=true;
#ifdef __3DS__
        z.submitted[i]=true;
#endif
        drawn[ndrawn++]=static_cast<uint16_t>(i);
    };
    memset(z.drawnLast, 0, sizeof(z.drawnLast));
    for (uint32_t j=0;j<z.numOrder;++j) {
        const uint16_t id=z.order[j];
        if (z.lod[id]==0) submitId(id);
    }
    for (uint32_t i=0;i<z.h.chunks;++i) if (z.lod[i]==0) submitId(i);
    memset(seen, 0, sizeof(seen));
    uint16_t farIds[Zone::kMaxChunks];
    uint32_t nfar=0;
    for (uint32_t i=0;i<z.h.chunks;++i)
        if (viewedDraw(i) && z.lod[i]==1) farIds[nfar++]=static_cast<uint16_t>(i);
    auto farPri=[&](uint16_t a, uint16_t b) {
        const bool standA=z.choice[a]==0, standB=z.choice[b]==0;
        if (standA!=standB) return standA;
        const float ra=screenRank(z.chunks[a], eye), rb=screenRank(z.chunks[b], eye);
        return ra != rb ? ra > rb : a < b;
    };
    for (uint32_t a=1;a<nfar;++a) {
        const uint16_t id=farIds[a];
        uint32_t at=a;
        while (at>0 && farPri(id, farIds[at-1])) { farIds[at]=farIds[at-1]; --at; }
        farIds[at]=id;
    }
    for (uint32_t j=0;j<nfar;++j) submitId(farIds[j]);
#ifdef __3DS__
    if (drawHook_)
        for (uint32_t j=0;j<ndrawn;++j) drawHook_(drawHookUser_, z.models[drawn[j]], z.lod[drawn[j]]==1);
    for (int pass=1;pass<=2;++pass) {
        renderer.setBlendPass(pass);
        for (uint32_t j=0;j<ndrawn;++j) renderer.drawModelCached(z.models[drawn[j]], identity);
    }
    renderer.setBlendPass(0);
#else
    (void)renderer;
#endif
}
int Zone::visibleZones(uint16_t* out,int capacity) const {
    if (!impl_ || impl_->cell<0) return 0;
    uint16_t ids[kMaxChunks+1];
    int count=1;
    ids[0]=branchZone();
    const Chunk& c=impl_->chunks[impl_->cell];
    auto add=[&](uint32_t chunk) {
        const uint16_t id=static_cast<uint16_t>(impl_->chunks[chunk].zone);
        bool found=false;
        for (int j=0;j<count;++j) if (ids[j]==id) found=true;
        if (!found && count<kMaxChunks+1) ids[count++]=id;
    };
    for (uint32_t i=0;i<c.numVis;++i) add(impl_->vis[c.firstVis+i]);
    for (uint32_t i=0;i<impl_->h.chunks;++i) if (impl_->extra[i]) add(i);
    if (out && capacity>0) std::copy(ids,ids+std::min(count,capacity),out);
    return count;
}
int Zone::describePlan(char* out, int capacity) const {
    if (!impl_ || !out || capacity<=0) return 0;
    const Impl& z=*impl_;
    int n=snprintf(out, capacity, "cell %d", z.cell);
    for (uint32_t j=0;j<z.numOrder && n<capacity-16;++j) {
        const uint16_t id=z.order[j];
        if (!z.inCone[id] && !z.drawnLast[id]) continue;
        const char mark=z.drawnLast[id] ? '*' : (z.resident[id] ? '-' : ' ');
        n+=snprintf(out+n, capacity-n, " %u:%c/%u%c", static_cast<unsigned>(id),
                    z.resident[id] ? static_cast<char>('0'+z.lod[id]) : 'x', static_cast<unsigned>(z.choice[id]), mark);
    }
    return n;
}

void Zone::setExtraVisible(const uint16_t* zones, int count) {
    if (!impl_) return;
    bool next[kMaxChunks]={};
    for (int k=0;k<count;++k)
        for (uint32_t i=0;i<impl_->h.chunks;++i)
            if (impl_->chunks[i].zone==zones[k]) next[i]=true;
    if (memcmp(next,impl_->extra,sizeof(next))!=0) {
        memcpy(impl_->extra,next,sizeof(next));
        impl_->extraDirty=true;
    }
}
uint16_t Zone::currentZone() const { return impl_ && impl_->cell>=0 ? static_cast<uint16_t>(impl_->chunks[impl_->cell].zone) : 0; }
uint16_t Zone::branchZone() const { return impl_ ? static_cast<uint16_t>(impl_->h.branch) : 0; }
int Zone::currentCell() const { return impl_ ? impl_->cell : -1; }
const float* Zone::boundsMin() const { static const float empty[3]={}; return impl_ ? impl_->min : empty; }
const float* Zone::boundsMax() const { static const float empty[3]={}; return impl_ ? impl_->max : empty; }
int Zone::numChunks() const { return impl_ ? static_cast<int>(impl_->h.chunks) : 0; }
int Zone::numVisible() const {
    if (!impl_ || impl_->cell<0) return 0;
    return static_cast<int>(impl_->chunks[impl_->cell].numVis);
}
uint16_t Zone::version() const { return impl_ ? impl_->h.version : 0; }
uint32_t Zone::triangles() const { return impl_ ? impl_->tris : 0; }
uint32_t Zone::drawCalls() const { return impl_ ? impl_->draws : 0; }
int Zone::chunkLod(int i) const { return impl_ && i>=0 && i<numChunks() && impl_->resident[i] ? impl_->lod[i] : -1; }
uint32_t Zone::geometryBytes() const { return impl_ ? impl_->geom : 0; }
uint32_t Zone::textureBytes() const { return impl_ ? impl_->tex : 0; }
int Zone::numTriggers() const { return impl_ ? static_cast<int>(impl_->h.triggers) : 0; }
const Zone::Trigger* Zone::trigger(int i) const { return i>=0 && i<numTriggers() ? &impl_->triggers[i] : nullptr; }
int Zone::triggersAt(const Vec3& p,float radius,int* out,int capacity,bool tunnelsOnly) const {
    if (!std::isfinite(radius) || radius<0 || !std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) return 0;
    int count=0;
    const float v[3]={p.x,p.y,p.z};
    for (int i=0;i<numTriggers();++i) {
        const Trigger& t=impl_->triggers[i];
        if (tunnelsOnly && t.kind!=2) continue;
        float d2=0;
        for (int a=0;a<3;++a) {
            const float d=std::max(std::max(t.min[a]-v[a],v[a]-t.max[a]),0.0f);
            d2+=d*d;
        }
        if (d2<=radius*radius) {
            if (out && count<capacity) out[count]=i;
            ++count;
        }
    }
    return count;
}
} // namespace tt::world
