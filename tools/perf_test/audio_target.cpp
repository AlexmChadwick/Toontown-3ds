// Step the real preview and loader together. The host DSP records submissions.
// Run via round_host.sh with TT_DATA pointing to the complete bake.
#include <cassert>
#include <cstring>
#include "audio/audio.h"
#include <fcntl.h>
static bool cancelDuringOpen;
static int observeOpen(const char* path, int flags) {
    const int fd = open(path, flags);
    if (cancelDuringOpen) {
        cancelDuringOpen = false;
        tt::audio::cancelPreparedSfx();
    }
    return fd;
}
#define open observeOpen
#include "world/asset_loader.cpp"
#undef open
#include "render/quality.h"
#include "core/memory.h"
#include <cstdlib>
#include <vector>

using u64 = uint64_t;
using s64 = int64_t;
using Result = int;
struct PageInfo {};
struct MemInfo { u32 base_addr, size, perm; };
struct ndspAdpcmData { u16 index; int16_t history0, history1; };
struct ndspWaveBuf { void* data_vaddr; u32 nsamples; bool looping; ndspAdpcmData* adpcm_data; u8 status; };
enum { NDSP_WBUF_FREE, NDSP_WBUF_QUEUED, NDSP_WBUF_PLAYING, NDSP_WBUF_DONE,
       NDSP_FORMAT_MONO_ADPCM, NDSP_FORMAT_MONO_PCM16, NDSP_INTERP_POLYPHASE,
       NDSP_INTERP_LINEAR, NDSP_OUTPUT_STEREO, MEMPERM_READWRITE };
static unsigned starts;
static bool highRate;
static unsigned spaceFree = 2 * 1024 * 1024;
static bool locked;
namespace tt::gpu {
bool highFrameRate() { return highRate; }
bool vblankLive() { return true; }
bool joinBounded(Thread, const char*) { return true; }
}
namespace tt::mem {
static size_t heap = kHeapBudget;
HeapReport heapReport() { return {0, heap, kLinearBudget, 0}; }
void linearLock() { assert(!locked); locked = true; }
void linearUnlock() { assert(locked); locked = false; }
}
void tt::log::write(const char*, ...) {}
void tt::crash::installForThisThread() {}
int LightEvent_WaitTimeout(LightEvent*, s64) { return 0; }
void LightEvent_Clear(LightEvent*) {}
void* linearAlloc(size_t n) { return malloc(n); }
void linearFree(void* p) { free(p); }
unsigned linearSpaceFree() { assert(locked); return spaceFree; }
int svcQueryMemory(MemInfo* m, PageInfo*, u32 addr) { *m = {addr, 0x80000, MEMPERM_READWRITE}; return 0; }
bool R_FAILED(Result r) { return r != 0; }
u64 osGetTime() { return 0; }
void DSP_FlushDataCache(void*, size_t) {}
int ndspInit() { return 0; }
void ndspExit() {}
void ndspChnWaveBufAdd(int, ndspWaveBuf* b) { ++starts; b->status = NDSP_WBUF_PLAYING; }
void ndspChnWaveBufClear(int) {}
void ndspChnSetMix(int, float*) {}
void ndspChnSetPaused(int, bool) {}
void ndspChnSetRate(int, float) {}
void ndspChnSetAdpcmCoefs(int, u16*) {}
void ndspChnSetFormat(int, u16) {}
void ndspChnSetInterp(int, int) {}
void ndspChnReset(int) {}
bool ndspChnIsPlaying(int) { return false; }
void ndspSetMasterVol(float) {}
void ndspSetOutputMode(int) {}
#include "audio/audio.cpp"

using namespace tt::audio;
using Loader = tt::world::AssetLoader;
using tt::world::step;
using tt::world::LoadStatus;

static void idle() {
    assert(!gStageOpen && !gStagedBytes.data && !gStage.data && !gStage.file && canPrepareSfx());
    assert(linearBytesUsed() == kMusicRingBytes && !locked && !Loader::pending());
    for (const auto& s : tt::world::gSlots) assert(!s.bytes.data && s.fd < 0);
}

static void finishPreview() {
    while (!gStage.ready()) {
        const auto before = gStage.offset;
        update();
        assert(gStage.offset > before && gStage.offset - before <= SfxStage::kChunk);
    }
}

static void play(const char* path, const SfxPrefix& p, const std::vector<u8>& samples) {
    const auto before = starts;
    const auto id = loadSfx(path);
    assert(id != kInvalidSfx && starts == before);
    const auto& s = gSfx[id];
    assert(s.bytes == samples.size() && !memcmp(s.data, samples.data(), s.bytes));
    assert(s.numSamples == p.header.numSamples && s.sampleRate == p.header.sampleRate);
    assert(s.encoding == p.header.encoding && !memcmp(s.coefs, p.channel.coefs, sizeof(s.coefs)));
    assert(!memcmp(&s.ctx, &p.ctx, sizeof(s.ctx)));
    assert(linearBytesUsed() == kMusicRingBytes + samples.size());
    const auto handle = playSfx(id);
    assert(handle && voicePlaying(handle) && starts == before + 1);
    freeSfx(id);
    assert(!voicePlaying(handle));
    idle();
}

static void profile(const char* path, bool newer, bool fast, bool fullHeap = true) {
    tt::render::setActiveQuality(newer, fast);
    tt::mem::heap = fullHeap ? tt::mem::kHeapBudget : tt::mem::kMinHeap;
    const bool workerRead = fast || (!newer && fullHeap);
    highRate = fast;
    FILE* in = fopen(path, "rb");
    SfxPrefix p;
    assert(in && readSfxPrefix(in, p));
    std::vector<u8> samples(p.header.blockBytes);
    assert(fread(samples.data(), 1, samples.size(), in) == samples.size());
    fclose(in);
    // Exercise a partial copy followed by cancellation or early playback.
    assert(samples.size() > SfxStage::kChunk);
    const auto initial = starts;
    prepareSfx(path);
    const auto ticket = gStageOpen;
    assert(ticket && Loader::poll(ticket) == LoadStatus::Pending);
    if (gReadAhead != workerRead) {
        fprintf(stderr, "%s %d selected %s instead of %s\n", newer ? "New" : "Old", fast ? 60 : 30,
                gReadAhead ? "worker read" : "open", workerRead ? "worker read" : "open");
        cancelPreparedSfx();
        shutdown();
        Loader::shutdown();
        exit(1);
    }
    if (samples.size() > 256 * 1024) {
        assert(step());
        update();
        idle();
        play(path, p, samples);
        assert(starts == initial + 1);
        printf("%s %d %s %zu bytes, oversize fallback\n", newer ? "New" : "Old", fast ? 60 : 30, path, samples.size());
        return;
    }
    prepareSfx("unrelated.tsnd");
    assert(gStageOpen == ticket && !preparedSfx("unrelated.tsnd"));
    update();
    assert(!gStage.data && step() && Loader::poll(ticket) == LoadStatus::Ready);
    // Changing targets during a job must keep its original ticket type.
    highRate = !fast;
    tt::render::setActiveQuality(newer, !fast);
    update();
    assert(Loader::poll(ticket) == LoadStatus::Invalid && gStage.data && !gStage.offset);
    assert(bool(gStagedBytes.data) == workerRead);
    assert((fileno(gStage.file) < 0) == workerRead);
    finishPreview();
    assert(!gStagedBytes.data && starts == initial);
    play(path, p, samples);

    highRate = fast;
    tt::render::setActiveQuality(newer, fast);
    prepareSfx(path);
    const auto cancelled = gStageOpen;
    cancelDuringOpen = true;
    assert(step() && !cancelDuringOpen && Loader::poll(cancelled) == LoadStatus::Invalid);
    idle();
    for (int phase = 0; phase < 5; ++phase) {
        prepareSfx(path);
        const auto t = gStageOpen;
        if (phase >= 1) assert(step());
        if (phase >= 2) update();
        if (phase >= 3) update();
        if (phase == 4) finishPreview();
        cancelPreparedSfx();
        assert(Loader::poll(t) == LoadStatus::Invalid);
        idle();
    }
    for (int phase = 0; phase < 3; ++phase) {
        prepareSfx(path);
        if (phase >= 1) assert(step());
        if (phase == 2) { update(); update(); assert(gStage.offset && !gStage.ready()); }
        play(path, p, samples);
    }
    spaceFree = 1024 * 1024;
    prepareSfx(path);
    assert(step());
    update();
    idle();
    spaceFree *= 2;
    play(path, p, samples);

    tt::world::LoadTicket held[Loader::kSlots]{};
    for (auto& t : held) { t = Loader::requestModel("visible"); assert(t); }
    prepareSfx(path);
    assert(!gStageOpen && !gReadAhead && preparedSfx(path));
    for (auto t : held) Loader::cancel(t);
    update();
    update();
    assert(gStage.data);
    play(path, p, samples);

    Loader::shutdown();
    failLoaderThread = true;
    Loader::init();
    prepareSfx(path);
    assert(!gStageOpen && !gReadAhead);
    update();
    update();
    assert(gStage.data);
    play(path, p, samples);
    Loader::shutdown();
    failLoaderThread = false;
    Loader::init();
    assert(starts == initial + 7);
    printf("%s %d %s %zu bytes, 7 exact playback events\n", newer ? "New" : "Old", fast ? 60 : 30, path, samples.size());
}
int main(int argc, char** argv) {
    assert(argc > 1);
    Loader::init();
    failLoaderThread = true; // Leave music idle.
    assert(init());
    failLoaderThread = false;
    for (int i = 1; i < argc; ++i)
        for (bool newer : {true,false})
            for (bool fast : {true,false}) profile(argv[i], newer, fast);
    // Reducing the regular heap keeps the open-only path at 30 fps.
    // The existing 60 fps path is independent of the boot heap size.
    for (bool fast : {true, false}) profile(argv[1], false, fast, false);
    shutdown();
    Loader::shutdown();
    assert(!linearBytesUsed());
}
