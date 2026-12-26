// Compile the real Anim window reader and ToonCache against an instrumented host GPU/allocator.
#include <3ds.h>
#define private public
#include "world/toon_cache.h"
#undef private
#include "render/toon_eye_slots.h"
#include "world/toon_anim.h"
#include "world/toon_playback.h"
#include "core/memory.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdarg>
#include <map>
#include <mutex>
#include <vector>
static std::map<void*,size_t> blocks;
static size_t live=0,peak=0,allocations=0,syncs=0;
static bool gpuBusy=false;
static int failAfter = -1;
void* linearAlloc(size_t n) {
    if (failAfter == 0) return nullptr;
    if (failAfter > 0) --failAfter;
    n=(n+127)&~size_t(127);void* p=std::malloc(n);assert(p);blocks[p]=n;live+=n;if(live>peak)peak=live;++allocations;return p;}
void linearFree(void* p) {if(!p)return;assert(!gpuBusy && blocks.count(p));live-=blocks[p];blocks.erase(p);std::free(p);}
void C3D_FrameSync() {gpuBusy=false;++syncs;}
void C3D_TexDelete(C3D_Tex* t) {linearFree(t->data);*t={};}
namespace tt::mem {std::mutex lock;void linearLock(){lock.lock();}void linearUnlock(){lock.unlock();}}
namespace tt::log {void write(const char*,...) {}}
namespace tt::crash {void installForThisThread() {}}
namespace tt::render {
Model::~Model(){unload();}
void Model::unload(){linearFree(vertices_);vertices_=nullptr;numVertices_=linearBytes_=0;}
bool Model::load(const char* path) {
    unload();FILE* f=std::fopen(path,"rb");if(!f)return false;
    unsigned char h[64];assert(std::fread(h,1,64,f)==64);std::memcpy(&numVertices_,h+12,4);
    u16 count=0;u32 table=0;std::memcpy(&count,h+8,2);std::memcpy(&table,h+44,4);
    u32 bytes=numVertices_*16+6;std::fseek(f,table,SEEK_SET);
    for(u16 i=0;i<count;i++){TexEntry e{};assert(std::fread(&e,sizeof(e),1,f)==1);bytes+=e.dataSize;}
    std::fclose(f);vertices_=linearAlloc(bytes);linearBytes_=bytes;return true;
}
bool loadTexture(FILE*,const TexEntry&,C3D_Tex*){return false;}
}
// ToonCache::pump is called after FrameBegin(SYNCDRAW), not as an extra vsync.
// Model that GPU completion boundary in the host harness before publishing buffers.
static void hostFrame(tt::world::ToonCache& cache) {
    gpuBusy = false;
    ++syncs;
    cache.pump();
}

static void checkResidentClip() {
    tt::render::Anim unloaded;
    const size_t before = allocations;
    assert(!unloaded.load("overflow.tta") && allocations == before);
    u32 first=1,second=1;
    float weight=1;
    tt::render::sampleClip(unloaded,0,&first,&second,&weight);
    assert(!first && !second && weight==0);
    int checks=0;
    for (const char* path : {"single.tta","run.tta","walk.tta","throw.tta"}) {
        tt::render::Anim clip;
        assert(clip.load(path));
        tt::render::sampleClip(clip,INFINITY,&first,&second,&weight);
        assert(!first && second==(clip.numFrames()>1 ? 1u : 0u) && weight==0);
        const u32 n=clip.numFrames();
        auto check=[&](float time) {
            float f=std::fmod(time*clip.fps(),static_cast<float>(n));
            if (f<0) f+=n;
            const u32 i=static_cast<u32>(f);
            const float blend=f-i;
            u32 a,b;
            float actual;
            tt::render::sampleClip(clip,time,&a,&b,&actual);
            assert(a==i%n && b==(i+1)%n);
            assert(!std::memcmp(&blend,&actual,sizeof(float)));
            ++checks;
        };
        for (int i=-500;i<=500;++i) check(i/30.f);
        for (float t : {-1e30f,-clip.duration(),-1e-9f,-0.f,clip.duration(),1e30f}) {
            check(t);
            check(std::nextafter(t,-INFINITY));
            check(std::nextafter(t,INFINITY));
        }
    }
    assert(!live);
    std::printf("PASS %d exact resident key and blend comparisons\n",checks);
}

static void checkLegacyEyeSlots() {
    using namespace tt::render;
    const char* dog = "sdmc:/3ds/toontown3ds/data/toon/head_dls_500.ttm";
    const char* horse = "sdmc:/3ds/toontown3ds/data/toon/head_hss_250.ttm";
    const char* lashes = "sdmc:/3ds/toontown3ds/data/toon/lashes_dl.ttm";
    TexEntry tex[3]{};
    for (auto& t : tex) t.width = t.height = 64;
    std::strcpy(tex[0].name, "pupils");
    std::strcpy(tex[1].name, "eyes");
    std::strcpy(tex[2].name, "avatar_palette_2tmla_1");
    Batch b[4]{};
    b[0].texture = 0xffff;
    for (u16 i = 1; i < 4; ++i) {
        b[i].blend = kBlendAlphaTest;
        b[i].texture = b[i].layer = i - 1;
    }
    // Dog pupils are on layer zero. Never change another model or an
    // incomplete set, even when its first few batches are a match.
    restoreToonEyeSlots("sdmc:/data/head_dls_500.ttm", b, 3, tex, 3);
    restoreToonEyeSlots(dog, b, 2, tex, 3);
    restoreToonEyeSlots(horse, b, 4, tex, 2);
    tex[1].height = 32;
    restoreToonEyeSlots(dog, b, 3, tex, 3);
    tex[1].height = 64;
    assert(!b[0].texSlot && !b[1].texSlot && !b[2].texSlot && !b[3].texSlot);
    b[2].texSlot = 5;
    restoreToonEyeSlots(dog, b, 3, tex, 3);
    assert(!b[1].texSlot && b[2].texSlot == 5);
    b[2].texSlot = 0;
    restoreToonEyeSlots(dog, b, 3, tex, 3);
    assert(!b[0].texSlot && b[1].texSlot == 6 && b[2].texSlot == 5);
    b[1].texSlot = b[2].texSlot = 0;
    b[1].layer = 2;
    restoreToonEyeSlots(horse, b, 4, tex, 3);
    assert(!b[0].texSlot && b[1].texSlot == 6 && b[2].texSlot == 5 && b[3].texSlot == 6);
    std::strcpy(tex[0].name, "avatar_palette_2tlla_1");
    b[1].layer = b[1].texSlot = 0;
    restoreToonEyeSlots(lashes, b + 1, 1, tex, 1);
    assert(b[1].texSlot == 7);
}

static void checkMotion() {
    using namespace tt::world;
    ToonCache cache;
    assert(cache.init(true) && cache.initFallback());
    const auto& look = cache.fallback();
    const size_t initial = allocations;
    int local = 0, leader = 1, follower = 2;
    cache.reserveLocalStream(&local);
    unsigned checks = 0;
    for (int hz : {30,60}) {
        for (ToonAnim clip : {kAnimRun,kAnimWalk,kAnimNeutral}) {
            for (int frame = 0; frame < hz * 10; ++frame) {
                hostFrame(cache);
                // Draw a peer one tick behind first. Its pose must not pin
                // the leading peer to last frame's window or cause disk I/O.
                for (int* actor : {&local,&follower,&leader}) {
                    const float t = (frame - (actor == &follower)) / float(hz) *
                                    (actor == &local && clip == kAnimWalk ? -1.f : 1.f);
                    ToonCache::Pose pose, right;
                    assert(cache.sample(actor,look,clip,t,true,&pose));
                    assert(cache.sample(actor,look,clip,t,true,&right));
                    int p = 0;
                    for (const auto* part : {look.legs,look.torso,look.head}) {
                        const float period = toonDuration(clip,part->key);
                        const auto expected = clipSample(t,12,(unsigned(period * 24 + .5f) + 1) / 2,true,period);
                        assert(pose.parts[p] && pose.parts[p] == right.parts[p]);
                        assert(pose.blend[p] == expected.blend && pose.blend[p] == right.blend[p]);
                        for (unsigned key = 0; key < 2; ++key) {
                            const auto actual = static_cast<const int16_t*>(pose.parts[p]->frame(key))[0];
                            assert(unsigned(actual) == (key ? expected.b : expected.a));
                        }
                        ++p;
                    }
                    ++checks;
                }
            }
        }
    }
    assert(allocations == initial);
    cache.shutdown();
    assert(!live);
    std::printf("PASS %u cached local and offset peer poses at 30/60 Hz in both eyes\n", checks);
}

static void checkCrowd(bool motion) {
    using namespace tt::world;
    constexpr int count = 64, peers = ToonCache::kStreamGroups - 1;
    static_assert(kAnimCount >= count);
    int owner[count] = {}, local = 0;
    ToonCache cache;
    assert(cache.init(motion) && cache.initFallback());
    cache.reserveLocalStream(&local);
    const auto& look = cache.fallback();
    const size_t initial = allocations;
    ToonCache::Pose left[peers], mine;
    auto equal = [](const ToonCache::Pose& a,const ToonCache::Pose& b) {
        for (int p=0;p<3;++p) assert(a.parts[p]==b.parts[p] && a.blend[p]==b.blend[p]);
    };
    // Exhaust the peer slots before drawing the local Toon. Both eyes
    // must agree during queuing, publication, sharing and a full-pool miss.
    for (int frame=0;frame<6;++frame) {
        hostFrame(cache);
        for (int eye=0;eye<2;++eye) {
            ToonCache::Pose pose;
            for (int i=0;i<count;++i) {
                const bool ok = cache.sample(&owner[i],look,i,.125f,true,&pose);
                assert(ok==(i<peers && (frame>=2 || (motion && i<=kAnimRun))));
                if (!ok) continue;
                if (eye) equal(pose,left[i]);
                else left[i]=pose;
            }
            assert(cache.sample(&local,look,kAnimWalk,.125f,true,&pose)==(frame>=2 || motion));
            if (frame<2) continue;
            assert(pose.parts[0]!=left[kAnimWalk].parts[0]);
            if (eye) equal(pose,mine);
            else mine=pose;
            // A valid owner earlier in the table must not hide a later
            // shareable pair. The owner's original pair remains intact.
            assert(cache.sample(&owner[0],look,kAnimThrow,.125f,true,&pose));
            equal(pose,left[kAnimThrow]);
            assert(cache.sample(&owner[0],look,kAnimNeutral,.125f,true,&pose));
            equal(pose,left[0]);
        }
    }
    // Free just one slot, reassign it, then age it out while keeping
    // the remaining slots pinned. Recycling is allowed after two full frames.
    cache.forget(&owner[0]);
    ToonCache::Pose pose;
    assert(!cache.sample(&owner[peers],look,peers,.125f,true,&pose));
    for (int i=0;i<2;++i) hostFrame(cache);
    assert(cache.sample(&owner[peers],look,peers,.125f,true,&pose));
    for (int frame=1;frame<=3;++frame) {
        hostFrame(cache);
        for (int i=1;i<peers;++i)
            assert(cache.sample(&owner[i],look,i,.125f,true,&pose));
        assert(!cache.sample(&owner[peers+1],look,peers+1,.125f,true,&pose));
    }
    hostFrame(cache);
    assert(!cache.sample(&owner[peers+1],look,peers+1,.125f,true,&pose));
    hostFrame(cache);
    assert(cache.sample(&owner[peers+1],look,peers+1,.125f,true,&pose));
    assert(allocations==initial);
    cache.shutdown();
    assert(!live);
    std::printf("PASS 64 distinct peer clips plus local, stereo sharing and recycling, motion=%d\n",motion);
}

static void checkPressure() {
    using namespace tt::world;
    // Fail each of the paired stream buffers in turn, including the last.
    for (int i = 0; i < ToonCache::kStreamGroups * 6; ++i) {
        ToonCache cache;
        failAfter = i;
        assert(!cache.init() && !cache.linearBytes() && blocks.empty());
    }
    failAfter = -1;
    ToonCache cache;
    assert(cache.init());
    const u32 room = ToonCache::kBudgetBytes - cache.linearBytes();
    for (int pass = 0; pass < 256; ++pass) {
        auto& part = cache.parts_[0];
        auto& cloth = cache.clothes_[0];
        part.state = cloth.state = SlotState::Ready;
        part.bytes = cloth.bytes = 128;
        cloth.tex.data = linearAlloc(128);
        part.lastUsed = ++cache.clock_;
        cloth.lastUsed = ++cache.clock_;
        if (pass % 2) std::swap(part.lastUsed, cloth.lastUsed);
        cloth.pinned = true;
        assert(!cache.admit(room) && cache.linearBytes() == ToonCache::kStreamBytes + 256);
        cloth.pinned = false;
        part.refs = 1;
        cloth.retiredFrame = cache.frame_;
        assert(!cache.admit(room - 128));
        part.refs = 0;
        hostFrame(cache);
        assert(cache.admit(room - 128));
        assert((part.state == SlotState::Free) == (pass % 2 == 0));
        assert((cloth.state == SlotState::Free) == (pass % 2 == 1));
        assert(cache.admit(room) && !cloth.tex.data);
        assert(cache.linearBytes() == ToonCache::kStreamBytes);
        assert(!cache.admit(UINT32_MAX));
    }
    // Fill both tables and pin their oldest entries. Replacement queues
    // must leave those entries alone even after their references drop.
    for (auto& p : cache.parts_) p.state = SlotState::Ready;
    for (auto& c : cache.clothes_) c.state = SlotState::Ready;
    cache.parts_[0].lastUsed = cache.clothes_[0].lastUsed = 0;
    cache.parts_[0].pinned = cache.clothes_[0].pinned = true;
    assert(cache.bookPart("replacement", false) == &cache.parts_[1]);
    cache.clothesFile_ = tmpfile();
    assert(cache.clothesFile_);
    cache.clothesMap_ = static_cast<u16*>(calloc(1, sizeof(u16)));
    cache.numClothesTex_ = cache.clothesCounts_[0] = 1;
    assert(!cache.bookClothing(1, 0));
    cache.clothes_[1].tex.data = linearAlloc(128);
    assert(cache.bookClothing(0, 0) == &cache.clothes_[1]);
    cache.shutdown();
    assert(!live && blocks.empty());
    puts("PASS stream OOM, mixed LRU, pins, fence, queued replacement shutdown");
}

int main() {
    checkPressure();
    checkCrowd(false);
    checkCrowd(true);
    checkMotion();
    checkLegacyEyeSlots();
    checkResidentClip();
    using namespace tt::world;
    ToonCache cache;assert(cache.init());assert(cache.linearBytes()==589824);
    assert(cache.initFallback());const auto& look=cache.fallback();assert(look.ready());
    const size_t initial=allocations;
    int owner=0;ToonCache::Pose pose;
    assert(!cache.sample(&owner,look,kAnimThrow,.25f,false,&pose));
    hostFrame(cache);assert(!cache.sample(&owner,look,kAnimThrow,.25f,false,&pose));
    hostFrame(cache);assert(cache.sample(&owner,look,kAnimThrow,.25f,false,&pose));
    for(int p=0;p<3;p++) {assert(pose.parts[p] && pose.parts[p]->numFrames()==2);const auto* frame=static_cast<const int16_t*>(pose.parts[p]->frame(0));assert(frame[0]==3);}
    int clone=0;ToonCache::Pose shared;
    assert(cache.sample(&clone,look,kAnimThrow,.26f,false,&shared));
    for(int p=0;p<3;p++) {
        assert(shared.parts[p]==pose.parts[p]);
        assert(pose.blend[p]==0 && shared.blend[p]==.26f*12-3);
    }
    // Two draws sharing a window still interpolate at each caller's own time.
    for (int i=0;i<256;++i) {
        const float t=.25f+i/4096.f;
        assert(cache.sample(i%2 ? &owner : &clone,look,kAnimThrow,t,false,&shared));
        for (int p=0;p<3;++p) {
            assert(shared.parts[p]==pose.parts[p]);
            assert(shared.blend[p]==t*12-3);
            C3D_Mtx m;
            shared.parts[p]->attach(0,1,shared.blend[p],&m);
            assert(m.r[0].w==t*12);
        }
    }
    assert(allocations==initial);
    C3D_Mtx attach;pose.parts[0]->attach(0,1,0,&attach);assert(attach.r[0].w==3);
    // Queue one clip, then replace it before publication: its generation must never draw.
    assert(!cache.sample(&owner,look,kAnimWalk,.25f,true,&pose));hostFrame(cache);
    assert(!cache.sample(&owner,look,kAnimRun,.5f,true,&pose));hostFrame(cache);hostFrame(cache);
    assert(cache.sample(&owner,look,kAnimRun,.5f,true,&pose));
    assert(static_cast<const int16_t*>(pose.parts[0]->frame(0))[0]==6);
    // A missing torso/head Curtsy must retain neutral attachments, not draw at the feet.
    assert(!cache.sample(&owner,look,kAnimCurtsy,.5f,false,&pose));hostFrame(cache);hostFrame(cache);
    assert(cache.sample(&owner,look,kAnimCurtsy,.5f,false,&pose));
    assert(pose.parts[1] && pose.parts[1]->hasAttach());pose.parts[1]->attach(0,1,0,&attach);assert(attach.r[0].w==0);
    assert(cache.sample(&clone,look,kAnimCurtsy,.53125f,false,&shared));
    assert(shared.blend[0]==.375f && shared.blend[1]==0 && shared.blend[2]==0);
    for(int i=0;i<200;i++) {
        const float t=(i%31)/60.0f;
        cache.sample(&owner,look,kAnimRun,t,true,&pose);gpuBusy=true;
        hostFrame(cache);hostFrame(cache);cache.sample(&owner,look,kAnimRun,t,true,&pose);
        assert(cache.linearBytes()<=ToonCache::kBudgetBytes);
    }
    assert(allocations==initial); // no frame-time linear allocations
    // Competing actors fill the pool. The local Toon must still get its own
    // walk window and recover from a transient read failure without stopping.
    int local=0, others[ToonCache::kStreamGroups]={};
    cache.reserveLocalStream(&local);
    for (int& other:others) cache.sample(&other,look,kAnimNeutral,.1f,true,&pose);
    hostFrame(cache);hostFrame(cache);
    const char* walk="sdmc:/3ds/toontown3ds/data/toon/legs_m_500_walk.tta";
    assert(std::rename(walk,"walk.tmp")==0);
    assert(!cache.sample(&local,look,kAnimWalk,.25f,true,&pose));
    hostFrame(cache);hostFrame(cache);
    assert(cache.sample(&local,look,kAnimWalk,.25f,true,&pose));
    assert(pose.parts[0]==&look.legs->neutral);
    assert(std::rename("walk.tmp",walk)==0);
    for (int i=0;i<34;i++) {
        cache.sample(&local,look,kAnimWalk,.25f,true,&pose);
        hostFrame(cache);
    }
    assert(cache.sample(&local,look,kAnimWalk,.25f,true,&pose));
    assert(static_cast<const int16_t*>(pose.parts[0]->frame(0))[0]==3);
    // While the first run window is queued or staged, both eyes must see
    // the last published walk stride, not the neutral model or a partial read.
    for (int i=0;i<2;i++) {
        assert(cache.sample(&local,look,kAnimRun,.5f,true,&pose));
        assert(static_cast<const int16_t*>(pose.parts[0]->frame(0))[0]==3);
        pose.parts[0]->attach(0,1,0,&attach);
        assert(attach.r[0].w==3);
        hostFrame(cache);
    }
    assert(cache.sample(&local,look,kAnimRun,.5f,true,&pose));
    assert(static_cast<const int16_t*>(pose.parts[0]->frame(0))[0]==6);
    assert(cache.sample(&local,look,kAnimWalk,.25f,true,&pose));
    assert(static_cast<const int16_t*>(pose.parts[0]->frame(0))[0]==6);
    assert(!cache.sample(&local,look,kAnimNeutral,0,true,&pose));
    assert(allocations==initial);
    // Corrupt/truncated windows never escape a read or invalidate the neutral buffers.
    tt::render::Anim bad;assert(bad.reserveWindow(3));
    FILE* f=std::fopen("bad.tta","rb");assert(f && !bad.readWindow(f,0,false,3));std::fclose(f);bad.unload();
    // The fixture stores the source key in vertex x and in the attachment translation.
    tt::render::Anim pair;
    assert(pair.reserveWindow(3));
    f=std::fopen(walk,"rb");
    uint16_t count=0;
    assert(f && !std::fseek(f,12,SEEK_SET) && std::fread(&count,2,1,f)==1 && count>2);
    auto keys=[&](float t, bool loop, int a, int b) {
        assert(pair.readWindow(f,t,loop,3));
        for (int i=0;i<2;i++) {
            const int expected=i ? b : a;
            assert(static_cast<const int16_t*>(pair.frame(i))[0]==expected);
            pair.attach(i,i,0,&attach);
            assert(attach.r[0].w==expected);
        }
    };
    keys(.1f,true,1,2);
    keys(-.01f,true,count-1,0);
    keys(100,false,count-1,count-1);
    std::fclose(f);
    pair.unload();
    cache.forget(&owner);
    // Hold different, expensive heads referenced until the hard cap refuses admission.
    ToonLook held[32];int denied=0;
    for(int i=4;i<32;i++) {auto dna=defaultToonDna();dna.head=static_cast<uint8_t>(i);cache.acquire(dna,ToonLod::High,&held[i]);hostFrame(cache);if(!held[i].ready())++denied;assert(cache.linearBytes()<=ToonCache::kBudgetBytes);}
    assert(denied>0 && peak<=ToonCache::kBudgetBytes);
    // Fill both sides of the stream with animated heads before switching to
    // a static head. Neither stale keys nor the previous blend may survive.
    const auto& fixed=held[4];
    assert(fixed.ready() && !fixed.head->animated && look.head->animated);
    const size_t beforeSwitch=allocations;
    for (float t : {.125f,.28125f}) {
        cache.sample(&owner,look,kAnimThrow,t,false,&pose);
        hostFrame(cache);
        hostFrame(cache);
        assert(cache.sample(&owner,look,kAnimThrow,t,false,&pose));
        assert(pose.parts[2] && pose.blend[2]==(t==.125f ? .5f : .375f));
    }
    shared=pose;
    // Legs and torso match, but a head mismatch must leave the output untouched.
    assert(!cache.sample(&owner,fixed,kAnimThrow,.296875f,false,&pose));
    for (int p=0;p<3;++p) {
        assert(pose.parts[p]==shared.parts[p] && pose.blend[p]==shared.blend[p]);
    }
    hostFrame(cache);
    hostFrame(cache);
    assert(cache.sample(&owner,fixed,kAnimThrow,.296875f,false,&pose));
    assert(cache.sample(&clone,fixed,kAnimThrow,.28125f,false,&shared));
    for (int p=0;p<2;++p) {
        assert(pose.parts[p] && pose.parts[p]==shared.parts[p]);
        assert(pose.blend[p]==.5625f && shared.blend[p]==.375f);
    }
    assert(!pose.parts[2] && !shared.parts[2] && pose.blend[2]==0 && shared.blend[2]==0);
    assert(allocations==beforeSwitch);
    int retry = 4;
    while (retry < 32 && held[retry].ready()) ++retry;
    assert(retry < 32 && held[retry].head && held[retry].head->state == SlotState::Failed);
    for (auto& heldLook : held) cache.release(&heldLook);
    hostFrame(cache);
    auto retryDna = defaultToonDna();
    retryDna.head = static_cast<u8>(retry);
    assert(cache.acquire(retryDna, ToonLod::High, &held[retry]) && held[retry].ready());
    cache.release(&held[retry]);
    hostFrame(cache);cache.shutdown();assert(live==0 && blocks.empty() && syncs>200);
    std::printf("PASS real stream/cache: atomic generations, coherent vertex/attach pairs, sparse fallback, no frame allocations, cap admission; peak=%zu bytes\n",peak);
}
