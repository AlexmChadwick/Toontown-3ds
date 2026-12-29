#include "core/gpu_sync.h"
#include "audio/audio.h"
#include "audio/prefill.h"
#include "audio/music_preview.h"
#include "audio/battle_opening.h"
#include "audio/sfx_stage.h"
#include "render/quality.h"
#include "world/asset_loader.h"

#include "core/crash.h"
#include "core/read_snapshot.h"

#include <3ds.h>
#include <cstdio>
#include <cstring>
#include <unistd.h>

#include "core/log.h"
#include "core/memory.h"

namespace tt::audio {

namespace {

bool validHeader(const char* path, const TsndHeader& h) {
    if (memcmp(h.magic, kTsndMagic, 4) != 0) {
        TT_LOG("audio: %s: not a .tsnd file", path);
        return false;
    }
    if (h.version != kTsndVersion) {
        TT_LOG("audio: %s: tsnd v%u, need v%u (re-run bake_audio.py)", path, h.version,
               kTsndVersion);
        return false;
    }
    bool ok = (h.encoding == kEncPcm16 || h.encoding == kEncAdpcm) &&
              (h.channels == 1 || h.channels == 2) && h.sampleRate >= 1000 &&
              h.sampleRate <= 48000 && h.numSamples > 0 && h.blockSamples > 0 &&
              h.numBlocks > 0 && h.blockStride == kBlockHeaderBytes + h.channels * h.blockBytes &&
              h.loopStart < h.loopEnd && h.loopEnd <= h.numSamples;
    if (ok && h.encoding == kEncAdpcm)
        ok = h.blockSamples % kAdpcmSamplesPerFrame == 0 &&
             h.loopStart % kAdpcmSamplesPerFrame == 0 &&
             h.blockBytes >= h.blockSamples / kAdpcmSamplesPerFrame * kAdpcmBytesPerFrame;
    if (ok && h.encoding == kEncPcm16) ok = h.blockBytes >= h.blockSamples * 2;
    if (!ok) {
        TT_LOG("audio: %s: bad tsnd header", path);
        return false;
    }
    return true;
}

bool readHeader(FILE* f, const char* path, TsndHeader& h, TsndChannel ch[2]) {
    if (fread(&h, sizeof(h), 1, f) != 1 || !validHeader(path, h)) return false;
    if (fread(ch, sizeof(TsndChannel), h.channels, f) != h.channels) {
        TT_LOG("audio: %s: truncated", path);
        return false;
    }
    return true;
}

// Byte offset of a sample inside one channel's block data (frame aligned for ADPCM).
inline uint32_t sampleByteOffset(uint8_t enc, uint32_t s) {
    return enc == kEncAdpcm ? s / kAdpcmSamplesPerFrame * kAdpcmBytesPerFrame : s * 2;
}

inline u16 ndspFormat(uint8_t enc) {
    return enc == kEncAdpcm ? NDSP_FORMAT_MONO_ADPCM : NDSP_FORMAT_MONO_PCM16;
}

inline float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

// True only between a successful ndspInit and ndspExit. Every ndsp* call checks it: with
// ndspInit failed (no DSP firmware) a channel call writes DSP memory that is not mapped (an
// older hardware crash was a data abort in ndspChnWaveBufClear at 0x1ff57ffe).
bool gNdspUp = false;

void setMix(int chn, float left, float right) {
    if (!gNdspUp) return;
    float mix[12] = {};
    mix[0] = left;
    mix[1] = right;
    ndspChnSetMix(chn, mix);
}

bool gOk = false;
size_t gLinearUsed = 0;

// ---------------------------------------------------------------- music ----

constexpr int kMaxSlots = 8;
constexpr int kStreamPrio = 0x30;       // AGENTS.md threads: 0x30-0x31, core 0
constexpr size_t kStreamStack = 16 * 1024;
constexpr s64 kStreamPollNs = 20 * 1000 * 1000; // 20 ms; one ADPCM block is ~450 ms

enum class Cmd : int { None, Start, Stop, Quit };

struct Music {
    // Owned by main while the stream thread is idle, by the stream thread while
    // `streaming` is true. Handover happens through cmd + wake/ack events.
    FILE* file = nullptr;
    TsndHeader hdr{};
    TsndChannel ch[2]{};
    bool loop = false;
    int numSlots = 0;
    uint8_t* ring = nullptr; // linear, kMusicRingBytes
    ndspWaveBuf wb[kMaxSlots][2]{};
    AdpcmCtx ctx[kMaxSlots][2]{};
    int nextSlot = 0;
    uint32_t cursor = 0;
    long filePos = -1;
    Startup lead{};
    bool primed = false;
    bool eof = false;

    // Thread state.
    Thread thread = nullptr;
    LightEvent wake;
    LightEvent ack;
    volatile Cmd cmd = Cmd::None;
    volatile bool streaming = false; // written by stream thread
    volatile bool ioError = false;
    volatile uint32_t underruns = 0;

    // Main-thread volume state.
    float volume = 0.8f;
    float fade = 1.0f;
    float fadePerMs = 0.0f; // > 0 while fading out
    float fadeInPerMs = 0.0f; // > 0 while fading in
    u64 lastTick = 0;
    float appliedGain = -1.0f;
};

Music gMusic;
static_assert(kMusicPrefix <= world::AssetLoader::kMaxPrefixBytes);
world::LoadTicket gMusicTicket = world::kNoTicket;
char gMusicPath[80] = {};
BattleOpening gBattleOpening;

void applyMusicGain() {
    float g = gMusic.volume * gMusic.fade;
    if (g == gMusic.appliedGain) return;
    gMusic.appliedGain = g;
    if (gMusic.hdr.channels == 2) {
        setMix(kMusicChannelL, g, 0.0f);
        setMix(kMusicChannelR, 0.0f, g);
    } else {
        setMix(kMusicChannelL, g, g);
    }
}

// Stream thread: is every wavebuf of the slot finished (or never queued)?
bool slotFree(int s) {
    for (int c = 0; c < gMusic.hdr.channels; ++c) {
        u8 st = gMusic.wb[s][c].status;
        if (st != NDSP_WBUF_FREE && st != NDSP_WBUF_DONE) return false;
    }
    return true;
}

bool allSlotsFree() {
    for (int s = 0; s < gMusic.numSlots; ++s)
        if (!slotFree(s)) return false;
    return true;
}

// Stream thread: read the next segment into slot s and queue it. Returns false on IO error.
bool fillSlot(int s, bool prefetched = false) {
    Music& m = gMusic;
    const TsndHeader& h = m.hdr;
    const uint32_t end = m.loop ? h.loopEnd : h.numSamples;
    const uint32_t block = m.cursor / h.blockSamples;
    const uint32_t inBlock = m.cursor - block * h.blockSamples;
    uint32_t segEnd = (block + 1) * h.blockSamples;
    if (segEnd > end) segEnd = end;

    uint8_t* slot = m.ring + size_t(s) * h.blockStride;
    if (!prefetched) {
        long off = long(h.dataOffset) + long(block) * long(h.blockStride);
        if (off != m.filePos && fseek(m.file, off, SEEK_SET) != 0) return false;
        if (fread(slot, h.blockStride, 1, m.file) != 1) {
            m.filePos = -1;
            return false;
        }
        m.filePos = off + long(h.blockStride);
        DSP_FlushDataCache(slot, h.blockStride);
    }

    const AdpcmCtx* blockCtx = reinterpret_cast<const AdpcmCtx*>(slot);
    for (int c = 0; c < h.channels; ++c) {
        ndspWaveBuf& wb = m.wb[s][c];
        memset(&wb, 0, sizeof(wb));
        wb.data_vaddr = slot + kBlockHeaderBytes + c * h.blockBytes +
                        sampleByteOffset(h.encoding, inBlock);
        wb.nsamples = segEnd - m.cursor;
        wb.looping = false;
        if (h.encoding == kEncAdpcm) {
            // Block starts carry their own decoder state; a mid-block start can only
            // be the loop point, whose state is in the channel table.
            m.ctx[s][c] = inBlock == 0 ? blockCtx[c] : m.ch[c].loopCtx;
            wb.adpcm_data = reinterpret_cast<ndspAdpcmData*>(&m.ctx[s][c]);
        }
        if (gNdspUp) ndspChnWaveBufAdd(c == 0 ? kMusicChannelL : kMusicChannelR, &wb);
    }

    m.cursor = segEnd;
    if (m.cursor >= end) {
        if (m.loop)
            m.cursor = h.loopStart;
        else
            m.eof = true;
    }
    return true;
}

void setupMusicChannels() {
    if (!gNdspUp) return;
    const TsndHeader& h = gMusic.hdr;
    for (int c = 0; c < h.channels; ++c) {
        int chn = c == 0 ? kMusicChannelL : kMusicChannelR;
        ndspChnReset(chn);
        ndspChnSetInterp(chn, NDSP_INTERP_POLYPHASE);
        ndspChnSetRate(chn, float(h.sampleRate));
        ndspChnSetFormat(chn, ndspFormat(h.encoding));
        if (h.encoding == kEncAdpcm)
            ndspChnSetAdpcmCoefs(chn, reinterpret_cast<u16*>(gMusic.ch[c].coefs));
        ndspChnSetPaused(chn, true);
    }
    gMusic.appliedGain = -1.0f;
    applyMusicGain();
}

void stopMusicChannels() {
    if (!gNdspUp) return;
    ndspChnWaveBufClear(kMusicChannelL);
    ndspChnWaveBufClear(kMusicChannelR);
    ndspChnReset(kMusicChannelL);
    ndspChnReset(kMusicChannelR);
}

void streamThread(void*) {
    tt::crash::installForThisThread(); // a fault here shows the crash screen, not a silent exit
    Music& m = gMusic;
    for (;;) {
        if (m.streaming)
            LightEvent_WaitTimeout(&m.wake, kStreamPollNs);
        else
            LightEvent_Wait(&m.wake);

        Cmd cmd = m.cmd;
        if (cmd != Cmd::None) {
            m.cmd = Cmd::None;
            if (cmd == Cmd::Quit || cmd == Cmd::Stop) {
                if (m.streaming) stopMusicChannels();
                m.streaming = false;
                LightEvent_Signal(&m.ack);
                if (cmd == Cmd::Quit) break;
                continue;
            }
            if (cmd == Cmd::Start) {
                // Main waits for this acknowledgement. Queue a safe lead for
                // both channels, then fill the rest on the stream thread.
                const int initial = m.lead.slots;
                const size_t bytes = m.lead.bytes;
                bool ok = true;
                if (bytes) {
                    if (!m.primed)
                        ok = fseek(m.file, long(m.hdr.dataOffset), SEEK_SET) == 0 &&
                             fread(m.ring, 1, bytes, m.file) == bytes;
                    if (ok) {
                        m.filePos = long(m.hdr.dataOffset) + long(bytes);
                        DSP_FlushDataCache(m.ring, bytes);
                    }
                }
                for (int s = 0; s < initial && ok && !m.eof; ++s) {
                    ok = fillSlot(s, bytes != 0);
                    m.nextSlot = (s + 1) % m.numSlots;
                }
                if (ok) {
                    for (int c = 0; c < m.hdr.channels; ++c)
                        if (gNdspUp) ndspChnSetPaused(c == 0 ? kMusicChannelL : kMusicChannelR, false);
                    m.streaming = true;
                } else {
                    stopMusicChannels();
                    m.ioError = true;
                }
                LightEvent_Signal(&m.ack);
                continue;
            }
        }

        if (!m.streaming) continue;

        // Refill finished slots, oldest first (they complete in queue order).
        while (!m.eof && slotFree(m.nextSlot)) {
            if (allSlotsFree()) ++m.underruns; // everything drained: audible gap
            if (!fillSlot(m.nextSlot)) {
                stopMusicChannels();
                m.streaming = false;
                m.ioError = true;
                break;
            }
            m.nextSlot = (m.nextSlot + 1) % m.numSlots;
        }
        if (m.streaming && m.eof && allSlotsFree()) {
            stopMusicChannels();
            m.streaming = false;
        }
    }
}

// Main thread: send a command and wait until the stream thread has handled it.
void sendCmd(Cmd c) {
    if (!gMusic.thread) return;
    LightEvent_Clear(&gMusic.ack);
    gMusic.cmd = c;
    LightEvent_Signal(&gMusic.wake);
    // Bounded: a stream thread stuck in an SD read must not hang the exit path.
    if (tt::gpu::vblankLive()) LightEvent_Wait(&gMusic.ack);
    else if (LightEvent_WaitTimeout(&gMusic.ack, 500LL * 1000 * 1000) != 0) // exiting
        TT_LOG("audio: stream thread did not ack cmd %d in 500 ms", int(c));
}

void stopMusicNow() {
    if (!gOk) return;
    sendCmd(Cmd::Stop);
    if (gMusic.file) fclose(gMusic.file);
    gMusic.file = nullptr;
    gMusic.fadePerMs = 0.0f;
    gMusic.fadeInPerMs = 0.0f;
    gMusic.eof = false;
}

// ------------------------------------------------------------------ sfx ----

struct Sfx {
    void* data = nullptr; // linear
    uint32_t bytes = 0;
    uint32_t numSamples = 0;
    uint32_t sampleRate = 0;
    uint8_t encoding = 0;
    int16_t coefs[16] = {};
    AdpcmCtx ctx{};
};

struct Voice {
    ndspWaveBuf wb[2]{}; // alternated so a stolen voice never rewrites a live struct
    ndspAdpcmData ctx[2]{};
    int cur = 0;
    SfxId sfx = kInvalidSfx;
    bool loop = false;
    uint16_t gen = 0;
    uint32_t startSeq = 0;
};

Sfx gSfx[kMaxSfx];
SfxStage gStage;
world::AssetLoader::FileBytes gStagedBytes;
bool gReadAhead = false;
world::LoadTicket gStageOpen = world::kNoTicket;
Voice gVoices[kNumSfxVoices];
uint32_t gVoiceSeq = 0;

inline int voiceChannel(int v) { return kSfxFirstChannel + v; }

bool voiceBusy(int v) {
    const Voice& vo = gVoices[v];
    if (vo.sfx == kInvalidSfx) return false;
    u8 st = vo.wb[vo.cur].status;
    return st == NDSP_WBUF_QUEUED || st == NDSP_WBUF_PLAYING;
}

void stopVoiceIndex(int v) {
    if (gNdspUp) ndspChnWaveBufClear(voiceChannel(v));
    gVoices[v].sfx = kInvalidSfx;
}

int voiceFromHandle(VoiceHandle h) {
    if (h == kNoVoice) return -1;
    int v = int(h & 0xFF) - 1;
    if (v < 0 || v >= kNumSfxVoices) return -1;
    if (gVoices[v].gen != uint16_t(h >> 8) || !voiceBusy(v)) return -1;
    return v;
}

void voiceMix(int v, float volume, float pan) {
    float g = clamp01(volume);
    if (pan < -1.0f) pan = -1.0f;
    if (pan > 1.0f) pan = 1.0f;
    // Centre = full level in both speakers (like upstream's non-positional SFX).
    float l = g * (pan > 0.0f ? 1.0f - pan : 1.0f);
    float r = g * (pan < 0.0f ? 1.0f + pan : 1.0f);
    setMix(voiceChannel(v), l, r);
}

} // namespace

// ------------------------------------------------------------- public API --

bool init() {
    if (gOk) return true;
    // ndsp uses shared channel buffers all the way to 0x1ff7ffff.
    // A service grant alone does not map those pages in an installed CIA.
    for (u32 addr = 0x1ff00000; addr < 0x1ff80000;) {
        MemInfo mem{};
        PageInfo page{};
        const Result query = svcQueryMemory(&mem, &page, addr);
        const u32 end = mem.base_addr + mem.size;
        if (R_FAILED(query) || end <= addr || (mem.perm & MEMPERM_READWRITE) != MEMPERM_READWRITE) {
            TT_LOG("audio: DSP memory unavailable at %08lX (query %08lX perm %lu) - silent mode",
                   (unsigned long)addr, (unsigned long)query, (unsigned long)mem.perm);
            return false;
        }
        addr = end;
    }
    TT_LOG("audio: DSP memory mapped");
    Result rc = ndspInit();
    if (R_FAILED(rc)) {
        TT_LOG("audio: ndspInit failed 0x%08lX (missing sdmc:/3ds/dspfirm.cdc?) - silent mode",
               (unsigned long)rc);
        return false;
    }
    gNdspUp = true;
    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    ndspSetMasterVol(1.0f);

    gMusic.ring = static_cast<uint8_t*>(linearAlloc(kMusicRingBytes));
    if (!gMusic.ring) {
        TT_LOG("audio: no linear memory for music ring - silent mode");
        gNdspUp = false;
        ndspExit();
        return false;
    }
    gLinearUsed = kMusicRingBytes;
    LightEvent_Init(&gMusic.wake, RESET_ONESHOT);
    LightEvent_Init(&gMusic.ack, RESET_ONESHOT);
    gMusic.cmd = Cmd::None;
    gMusic.streaming = false;
    gMusic.thread = threadCreate(streamThread, nullptr, kStreamStack, kStreamPrio, 0, false);
    if (!gMusic.thread) {
        TT_LOG("audio: stream thread failed - music disabled");
    }
    for (Voice& v : gVoices) v = Voice{};
    gOk = true;
    TT_LOG("audio: ndspInit OK, music ring %u KB", unsigned(kMusicRingBytes / 1024));
    return true;
}

void shutdown() {
    if (!gOk) return;
    stopMusicNow();
    gBattleOpening = {};
    if (gMusic.thread) {
        sendCmd(Cmd::Quit);
        tt::gpu::joinBounded(gMusic.thread, "audio stream");
        gMusic.thread = nullptr;
    }
    for (int v = 0; v < kNumSfxVoices; ++v) stopVoiceIndex(v);
    cancelPreparedSfx();
    for (SfxId i = 0; i < kMaxSfx; ++i) freeSfx(i);
    gNdspUp = false;
    ndspExit();
    linearFree(gMusic.ring);
    gMusic.ring = nullptr;
    gLinearUsed = 0;
    gOk = false;
}

bool available() { return gOk; }

void preloadBattleOpening() {
    if (!gOk || !gMusic.thread) return;
    if (FILE* f = fopen(kBattleTrack, "rb")) {
        if (gBattleOpening.read(f)) TT_LOG("audio: cached battle opening");
        fclose(f);
    }
}

void cancelPreparedMusic() {
    if (gMusicTicket) world::AssetLoader::cancel(gMusicTicket);
    gMusicTicket = world::kNoTicket;
    gMusicPath[0] = 0;
}

void prepareMusic(const char* path) {
    if (!gOk || !gMusic.thread || !strcmp(gMusicPath, path)) return;
    cancelPreparedMusic();
    if (strlen(path) >= sizeof(gMusicPath)) return;
    strcpy(gMusicPath, path);
    gMusicTicket = world::AssetLoader::requestPrefix(path, kMusicPrefix);
}

bool musicPrepared(const char* path) {
    return gMusicTicket && !strcmp(gMusicPath, path) &&
           world::AssetLoader::poll(gMusicTicket) == world::LoadStatus::Ready;
}

void BattleMusic::reset() {
    if (ticket_ && ticket_ == gMusicTicket) cancelPreparedMusic();
    *this = {};
}

bool BattleMusic::update(bool active, bool stageOpening, uint32_t nowMs) {
    if (!active) {
        if (!entered_) return false;
        const bool restore = playing_ && available();
        reset();
        return restore;
    }
    constexpr int fadeMs = 200;
    if (!entered_) {
        entered_ = true;
        if (!available()) return false;
        if (stageOpening && !gMusicPath[0]) {
            prepareMusic(kBattleTrack);
            ticket_ = gMusicTicket;
            requested_ = nowMs;
            if (!ticket_) cancelPreparedMusic();
        }
    } else if (!ticket_) {
        return false; // One attempt per battle, including a missing file.
    }
    if (ticket_) {
        // The destination or picker may have taken the shared preview.
        if (ticket_ != gMusicTicket) {
            ticket_ = 0;
            return false;
        }
        // Leave the current music running for at most one fade interval.
        // The battle, input and movie clocks continue while the worker reads.
        if (nowMs - requested_ < fadeMs && world::AssetLoader::poll(ticket_) == world::LoadStatus::Pending)
            return false;
    }
    playing_ = playMusic(kBattleTrack, true, fadeMs);
    if (ticket_ && ticket_ == gMusicTicket) cancelPreparedMusic(); // fallback or timeout
    ticket_ = 0;
    return !playing_;
}

bool playMusic(const char* path, bool loop, int fadeInMs) {
    if (!gOk || !gMusic.thread) return false;
    stopMusicNow();

    world::AssetLoader::FileBytes prefix;
    FILE* f = nullptr;
    FILE* header = nullptr;
    if (musicPrepared(path)) {
        const int fd = world::AssetLoader::takePrefix(gMusicTicket, prefix);
        if (fd >= 0) {
            gMusicTicket = world::kNoTicket;
            gMusicPath[0] = 0;
            f = fdopen(fd, "rb");
            if (!f) close(fd);
            else {
                header = fmemopen(prefix.data.get(), prefix.size, "rb");
                if (!header) {
                    fclose(f);
                    f = nullptr;
                }
            }
        }
    }
    if (!f) f = fopen(path, "rb");
    if (!f) {
        TT_LOG("audio: cannot open %s", path);
        return false;
    }
    setvbuf(f, nullptr, _IONBF, 0); // fread straight into linear memory, no stdio buffer
    Music& m = gMusic;
    const bool fromPreview = header != nullptr;
    const bool valid = readHeader(header ? header : f, path, m.hdr, m.ch);
    if (header) fclose(header);
    if (!valid) {
        fclose(f);
        return false;
    }
    int slots = int(kMusicRingBytes / m.hdr.blockStride);
    if (slots > kMaxSlots) slots = kMaxSlots;
    if (slots < 3) {
        TT_LOG("audio: %s: block %lu B too big for the %u KB ring", path,
               (unsigned long)m.hdr.blockStride, unsigned(kMusicRingBytes / 1024));
        fclose(f);
        return false;
    }
    m.file = f;
    m.filePos = -1;
    m.numSlots = slots;
    m.loop = loop && (m.hdr.flags & kFlagLoop);
    m.lead = musicStartup(m.hdr, m.loop, slots, kMusicRingBytes);
    const auto* opening = fromPreview && matchesPrefix(m.hdr, m.lead, prefix.size)
        ? prefix.data.get() + m.hdr.dataOffset : gBattleOpening.position(f, path, m.hdr, m.lead);
    m.primed = opening != nullptr;
    // Stop was acknowledged before this copy. The stream thread retains
    // the normal flush, queue, channel start and acknowledgement order.
    if (m.primed) {
        memcpy(m.ring, opening, m.lead.bytes);
        TT_LOG("audio: staged %u opening music bytes", unsigned(m.lead.bytes));
    }
    m.cursor = 0;
    m.eof = false;
    m.nextSlot = 0;
    m.ioError = false;
    memset(m.wb, 0, sizeof(m.wb));
    m.fade = fadeInMs > 0 ? 0.0f : 1.0f;
    m.fadePerMs = 0.0f;
    m.fadeInPerMs = fadeInMs > 0 ? 1.0f / float(fadeInMs) : 0.0f;
    m.lastTick = osGetTime();
    setupMusicChannels();
    sendCmd(Cmd::Start);
    if (!m.streaming) {
        TT_LOG("audio: %s: read error", path);
        fclose(m.file);
        m.file = nullptr;
        m.ioError = false;
        return false;
    }
    TT_LOG("audio: music %s (%lu Hz, %u ch, %d slots)", path, (unsigned long)m.hdr.sampleRate,
           unsigned(m.hdr.channels), slots);
    return true;
}

void stopMusic(int fadeMs) {
    if (!gOk || !gMusic.file) return;
    if (fadeMs <= 0) {
        stopMusicNow();
        return;
    }
    gMusic.fadePerMs = 1.0f / float(fadeMs);
    gMusic.fadeInPerMs = 0.0f;
    gMusic.lastTick = osGetTime();
}

bool musicPlaying() { return gOk && gMusic.streaming; }

void setMusicVolume(float v) {
    gMusic.volume = clamp01(v);
    if (gOk && gMusic.file) applyMusicGain();
}

bool canPrepareSfx() { return gOk && !gStage.path[0]; }

void prepareSfx(const char* path) {
    if (!canPrepareSfx()) return;
    gStage.queue(path);
    // The SD open alone can take 20 ms. Keep the existing incremental
    // main-thread path when there is no worker or no spare loader slot.
    if (!gStage.path[0]) return;
    gReadAhead = false;
    // At 30 fps on Old, a cue can still overlap scenery uploads. Only
    // spend the extra preview buffer there with the full boot heap.
    if (gpu::highFrameRate() ||
        (!render::baseQuality().new3ds && mem::heapReport().heap >= mem::kHeapBudget)) {
        gStageOpen = world::AssetLoader::requestRead(gStage.path);
        if (gStageOpen) { gReadAhead = true; return; }
    }
    gStageOpen = world::AssetLoader::requestOpen(gStage.path);
}

bool preparedSfx(const char* path, bool* ready) {
    const bool match = gStage.path[0] && path && !strcmp(gStage.path, path);
    if (ready) *ready = match && gStage.ready();
    return match;
}

void cancelPreparedSfx() {
    if (gStageOpen) {
        world::AssetLoader::cancel(gStageOpen);
        gStageOpen = world::kNoTicket;
    }
    if (auto* data = gStage.release()) {
        mem::LinearGuard guard;
        linearFree(data);
        gLinearUsed -= gStage.prefix.header.blockBytes;
    }
    gStagedBytes = {};
}

static void advancePreparedSfx() {
    if (!gStage.path[0] || gStage.ready()) return;
    if (gStageOpen) {
        if (world::AssetLoader::poll(gStageOpen) == world::LoadStatus::Pending) return;
        if (gReadAhead) {
            if (!world::AssetLoader::takeRead(gStageOpen, gStagedBytes)) { cancelPreparedSfx(); return; }
            gStage.file = fmemopen(gStagedBytes.data.get(), gStagedBytes.size, "rb");
            if (!gStage.file) { cancelPreparedSfx(); return; }
        } else {
            const int fd = world::AssetLoader::takeOpen(gStageOpen);
            if (fd < 0) { cancelPreparedSfx(); return; }
            gStage.file = fdopen(fd, "rb");
            if (!gStage.file) { close(fd); cancelPreparedSfx(); return; }
        }
        gStageOpen = world::kNoTicket;
        setvbuf(gStage.file, nullptr, _IONBF, 0);
    }
    const bool ok = gStage.advance([](const TsndHeader& h) -> uint8_t* {
        constexpr size_t budget = 2 * 1024 * 1024;
        if (!validHeader(gStage.path, h) || h.channels != 1 || h.numBlocks != 1 ||
            !h.blockBytes || h.blockBytes > 256 * 1024 || gLinearUsed + h.blockBytes > budget)
            return nullptr;
        mem::LinearGuard guard;
        // Leave room for foreground loads. Prefetch is optional on tight maps.
        if (linearSpaceFree() < h.blockBytes + 1024 * 1024) return nullptr;
        auto* data = static_cast<uint8_t*>(linearAlloc(h.blockBytes));
        if (data) gLinearUsed += h.blockBytes;
        return data;
    });
    if (!ok) cancelPreparedSfx();
    else if (gStage.ready()) {
        gStagedBytes = {}; // readChunk closed the memory stream
        DSP_FlushDataCache(gStage.data, gStage.offset);
    }
}

static void publishSfx(Sfx& s, const SfxPrefix& prefix, void* data) {
    s.data = data;
    s.bytes = prefix.header.blockBytes;
    s.numSamples = prefix.header.numSamples;
    s.sampleRate = prefix.header.sampleRate;
    s.encoding = prefix.header.encoding;
    memcpy(s.coefs, prefix.channel.coefs, sizeof(s.coefs));
    s.ctx = prefix.ctx;
}

SfxId loadSfx(const char* path) {
    return loadSfx(path, nullptr);
}

SfxId loadSfx(const char* path, data::SnapshotBytes* preview) {
    if (!gOk) return kInvalidSfx;
    SfxId id = kInvalidSfx;
    for (SfxId i = 0; i < kMaxSfx; ++i)
        if (!gSfx[i].data) {
            id = i;
            break;
        }
    // A cue can arrive after the loader publishes its descriptor but before
    // the next update. Reuse it immediately instead of opening the file twice.
    if (id != kInvalidSfx && gStageOpen && !strcmp(gStage.path, path))
        advancePreparedSfx();
    if (gStage.path[0] && !strcmp(gStage.path, path)) {
        if (id != kInvalidSfx && gStage.data && !gStage.ready()) {
            // A slow card or skipped frames used up the lead-in. Finish only
            // the remaining bytes now, rather than reopening a partial file.
            if (gStage.readChunk(UINT32_MAX)) DSP_FlushDataCache(gStage.data, gStage.offset);
        }
        if (id != kInvalidSfx && gStage.ready()) {
            auto* payload = gStage.release();
            gStagedBytes = {};
            publishSfx(gSfx[id], gStage.prefix, payload);
            return id;
        }
        cancelPreparedSfx();
    }
    if (id == kInvalidSfx) {
        TT_LOG("audio: sfx table full (%d)", kMaxSfx);
        return kInvalidSfx;
    }
    data::ReadSnapshot source(path, preview, data::ReadSnapshot::OnMiss::Stream);
    FILE* f = source.get();
    if (!f) {
        TT_LOG("audio: cannot open %s", path);
        return kInvalidSfx;
    }
    setvbuf(f, nullptr, _IONBF, 0);
    SfxPrefix prefix;
    const TsndHeader& h = prefix.header;
    if (!readSfxPrefix(f, prefix)) {
        TT_LOG("audio: %s: truncated SFX prefix", path);
        return kInvalidSfx;
    }
    if (!validHeader(path, h)) return kInvalidSfx;
    if (h.channels != 1 || h.numBlocks != 1) {
        TT_LOG("audio: %s: SFX must be mono, single block", path);
        return kInvalidSfx;
    }
    uint32_t bytes = h.blockBytes;
    void* data;
    {
        mem::LinearGuard g; // the asset loader thread allocates linear memory too
        data = linearAlloc(bytes);
    }
    if (!data && gStage.data) {
        // A foreground cue always takes precedence over a future one.
        cancelPreparedSfx();
        mem::LinearGuard guard;
        data = linearAlloc(bytes);
    }
    if (!data) {
        TT_LOG("audio: %s: out of linear memory (%lu B)", path, (unsigned long)bytes);
        return kInvalidSfx;
    }
    const bool ok = fread(data, bytes, 1, f) == 1;
    if (!ok) {
        TT_LOG("audio: %s: truncated", path);
        mem::LinearGuard g;
        linearFree(data);
        return kInvalidSfx;
    }
    DSP_FlushDataCache(data, bytes);
    publishSfx(gSfx[id], prefix, data);
    gLinearUsed += bytes;
    return id;
}

void freeSfx(SfxId id) {
    if (id < 0 || id >= kMaxSfx || !gSfx[id].data) return;
    for (int v = 0; v < kNumSfxVoices; ++v)
        if (gVoices[v].sfx == id) stopVoiceIndex(v);
    {
        mem::LinearGuard g;
        linearFree(gSfx[id].data);
    }
    gLinearUsed -= gSfx[id].bytes;
    gSfx[id] = Sfx{};
}

VoiceHandle playSfx(SfxId id, float volume, float pan, bool loop) {
    if (!gOk || id < 0 || id >= kMaxSfx || !gSfx[id].data) return kNoVoice;
    const Sfx& s = gSfx[id];

    // Free voice, else steal the oldest one-shot, else the oldest loop.
    int pick = -1;
    for (int v = 0; v < kNumSfxVoices && pick < 0; ++v)
        if (!voiceBusy(v)) pick = v;
    for (int pass = 0; pass < 2 && pick < 0; ++pass) {
        uint32_t oldest = 0;
        for (int v = 0; v < kNumSfxVoices; ++v) {
            if (pass == 0 && gVoices[v].loop) continue;
            uint32_t age = gVoiceSeq - gVoices[v].startSeq;
            if (pick < 0 || age > oldest) {
                pick = v;
                oldest = age;
            }
        }
    }
    if (pick < 0) return kNoVoice; // unreachable with kNumSfxVoices > 0

    Voice& vo = gVoices[pick];
    int chn = voiceChannel(pick);
    if (vo.sfx != kInvalidSfx) ndspChnWaveBufClear(chn);
    ndspChnReset(chn);
    ndspChnSetInterp(chn, NDSP_INTERP_LINEAR);
    ndspChnSetRate(chn, float(s.sampleRate));
    ndspChnSetFormat(chn, ndspFormat(s.encoding));
    if (s.encoding == kEncAdpcm)
        ndspChnSetAdpcmCoefs(chn, reinterpret_cast<u16*>(gSfx[id].coefs));
    voiceMix(pick, volume, pan);

    vo.cur ^= 1;
    ndspWaveBuf& wb = vo.wb[vo.cur];
    memset(&wb, 0, sizeof(wb));
    wb.data_vaddr = s.data;
    wb.nsamples = s.numSamples;
    wb.looping = loop;
    if (s.encoding == kEncAdpcm) {
        vo.ctx[vo.cur].index = s.ctx.ps;
        vo.ctx[vo.cur].history0 = s.ctx.hist0;
        vo.ctx[vo.cur].history1 = s.ctx.hist1;
        wb.adpcm_data = &vo.ctx[vo.cur];
    }
    vo.sfx = id;
    vo.loop = loop;
    vo.gen = uint16_t(vo.gen + 1);
    if (vo.gen == 0) vo.gen = 1;
    vo.startSeq = ++gVoiceSeq;
    ndspChnWaveBufAdd(chn, &wb);
    return (VoiceHandle(vo.gen) << 8) | VoiceHandle(pick + 1);
}

void stopVoice(VoiceHandle h) {
    if (!gOk) return;
    int v = voiceFromHandle(h);
    if (v >= 0) stopVoiceIndex(v);
}

bool voicePlaying(VoiceHandle h) { return gOk && voiceFromHandle(h) >= 0; }

void setVoiceVolume(VoiceHandle h, float volume, float pan) {
    if (!gOk) return;
    int v = voiceFromHandle(h);
    if (v >= 0) voiceMix(v, volume, pan);
}

int freeVoices() {
    if (!gOk) return 0;
    int n = 0;
    for (int v = 0; v < kNumSfxVoices; ++v)
        if (!voiceBusy(v)) ++n;
    return n;
}

void setMasterVolume(float v) {
    if (gOk && gNdspUp) ndspSetMasterVol(clamp01(v));
}

void update() {
    if (!gOk) return;
    advancePreparedSfx();
    Music& m = gMusic;
    // Once per session, distinguish a request from DSP-confirmed playback.
    static bool heardMusic = false, heardSfx = false;
    if (!heardMusic && m.file && ndspChnIsPlaying(kMusicChannelL)) {
        TT_LOG("audio: DSP music playing");
        heardMusic = true;
    }
    if (!heardSfx) {
        for (int i = 0; i < kNumSfxVoices; ++i) {
            if (gVoices[i].sfx == kInvalidSfx || !ndspChnIsPlaying(voiceChannel(i))) continue;
            TT_LOG("audio: DSP SFX playing, id %d", int(gVoices[i].sfx));
            heardSfx = true;
            break;
        }
    }
    if (m.ioError) {
        m.ioError = false;
        TT_LOG("audio: music read error, stream stopped");
    }
    if (m.file && m.fadeInPerMs > 0.0f) {
        u64 now = osGetTime();
        float dt = float(now - m.lastTick);
        m.lastTick = now;
        m.fade += dt * m.fadeInPerMs;
        if (m.fade >= 1.0f) {
            m.fade = 1.0f;
            m.fadeInPerMs = 0.0f;
        }
        applyMusicGain();
    }
    if (m.file && m.fadePerMs > 0.0f) {
        u64 now = osGetTime();
        float dt = float(now - m.lastTick);
        m.lastTick = now;
        m.fade -= dt * m.fadePerMs;
        if (m.fade <= 0.0f) {
            m.fade = 0.0f;
            stopMusicNow();
            return;
        }
        applyMusicGain();
    }
    // A finished non-looping track: release the file on the main thread.
    if (m.file && !m.streaming) {
        stopMusicNow();
    }
}

size_t linearBytesUsed() { return gLinearUsed; }

uint32_t musicUnderruns() { return gMusic.underruns; }

} // namespace tt::audio
