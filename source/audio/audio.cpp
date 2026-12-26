#include "core/gpu_sync.h"
#include "audio/audio.h"
#include "audio/prefill.h"
#include "audio/sfx_stage.h"
#include "world/asset_loader.h"

#include "core/crash.h"

#include <3ds.h>
#include <atomic>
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
              h.numBlocks == 1 + (h.numSamples - 1) / h.blockSamples &&
              h.blockStride == kBlockHeaderBytes + uint64_t(h.channels) * h.blockBytes &&
              h.dataOffset >= sizeof(TsndHeader) + h.channels * sizeof(TsndChannel) &&
              h.dataSize == uint64_t(h.numBlocks) * h.blockStride &&
              uint64_t(h.dataOffset) + h.dataSize <= INT32_MAX &&
              h.loopStart < h.loopEnd && h.loopEnd <= h.numSamples;
    if (ok && h.encoding == kEncAdpcm)
        ok = h.blockSamples % kAdpcmSamplesPerFrame == 0 &&
             h.loopStart % kAdpcmSamplesPerFrame == 0 &&
             h.blockBytes >= h.blockSamples / kAdpcmSamplesPerFrame * kAdpcmBytesPerFrame;
    if (ok && h.encoding == kEncPcm16) ok = h.blockBytes >= uint64_t(h.blockSamples) * 2;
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
constexpr size_t kAudioBudget = 2 * 1024 * 1024;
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
    bool eof = false;

    // Thread state.
    Thread thread = nullptr;
    LightEvent wake;
    LightEvent ack;
    std::atomic<Cmd> cmd{Cmd::None};
    std::atomic<bool> streaming{false}; // written by stream thread
    std::atomic<bool> ioError{false};
    std::atomic<uint32_t> underruns{0};

    // Main-thread volume state.
    float volume = 0.8f;
    float fade = 1.0f;
    float fadeStart = 1.0f;
    bool fadingOut = false;
    int durationMs = 0;
    u64 fadeTick = 0;
    float appliedGain = -1.0f;
};

Music gMusic;

// Only the main thread owns a pending track. Keep the validated file open
// through the fade so a missing destination can still trigger caller fallback.
struct Track {
    FILE* file = nullptr;
    TsndHeader hdr{};
    TsndChannel ch[2]{};
    bool loop = false;
    int fadeInMs = 0;
    int slots = 0;
};
Track gNext;

void discardNext() {
    if (gNext.file) fclose(gNext.file);
    gNext = Track{};
}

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
    if (!m.ring || !m.file || block >= h.numBlocks || m.cursor >= end) return false;
    const uint32_t remaining = h.blockSamples - inBlock;
    const uint32_t segEnd = remaining < end - m.cursor ? m.cursor + remaining : end;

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

        Cmd cmd = m.cmd.exchange(Cmd::None);
        if (cmd != Cmd::None) {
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
                const size_t fullBytes = prefillBytes(m.loop ? m.hdr.loopEnd : m.hdr.numSamples,
                    m.hdr.blockSamples, m.hdr.numBlocks, m.hdr.blockStride, m.numSlots, kMusicRingBytes);
                const int initial = startupSlots(m.numSlots, m.hdr.blockSamples, m.hdr.sampleRate, fullBytes);
                const size_t bytes = fullBytes ? size_t(initial) * m.hdr.blockStride : 0;
                bool ok = true;
                if (bytes) {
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
        while (m.cmd == Cmd::None && !m.eof && slotFree(m.nextSlot)) {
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
    // Only live playback commands need an ack. Shutdown uses joinBounded.
    LightEvent_Wait(&gMusic.ack);
}

void releaseMusicFile() {
    if (gMusic.file) fclose(gMusic.file);
    gMusic.file = nullptr;
    gMusic.durationMs = 0;
    gMusic.fadingOut = false;
    gMusic.eof = false;
}

void stopMusicNow() {
    if (!gMusic.file) return;
    sendCmd(Cmd::Stop);
    releaseMusicFile();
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
    uint32_t gen = 0;
    uint32_t startSeq = 0;
};

Sfx gSfx[kMaxSfx];
SfxStage gStage;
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
    if (gVoices[v].gen != (h >> 8) || !voiceBusy(v)) return -1;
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
    if (gMusic.thread) return false; // previous shutdown left a worker behind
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

    {
        mem::LinearGuard guard;
        gMusic.ring = static_cast<uint8_t*>(linearAlloc(kMusicRingBytes));
    }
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
    gMusic.ioError = false;
    gMusic.underruns = 0;
    gOk = true;
    TT_LOG("audio: ndspInit OK, music ring %u KB", unsigned(kMusicRingBytes / 1024));
    return true;
}

void shutdown() {
    if (!gOk) return;
    gOk = false;
    discardNext();
    if (gMusic.thread) {
        // A stalled read still owns the file, ring and DSP channels. Leave
        // them intact for process teardown if the exit deadline expires.
        gMusic.cmd = Cmd::Quit;
        LightEvent_Signal(&gMusic.wake);
        if (!tt::gpu::joinBounded(gMusic.thread, "audio stream")) return;
        gMusic.thread = nullptr;
    }
    releaseMusicFile();
    for (int v = 0; v < kNumSfxVoices; ++v) stopVoiceIndex(v);
    cancelPreparedSfx();
    for (SfxId i = 0; i < kMaxSfx; ++i) freeSfx(i);
    gNdspUp = false;
    ndspExit();
    mem::LinearGuard guard;
    linearFree(gMusic.ring);
    gMusic.ring = nullptr;
    gLinearUsed = 0;
}

bool available() { return gOk; }

static bool startNext() {
    stopMusicNow();
    Music& m = gMusic;
    m.file = gNext.file;
    m.hdr = gNext.hdr;
    memcpy(m.ch, gNext.ch, sizeof(m.ch));
    m.numSlots = gNext.slots;
    m.loop = gNext.loop && (m.hdr.flags & kFlagLoop);
    const int fadeInMs = gNext.fadeInMs;
    gNext = Track{};
    m.filePos = -1;
    m.cursor = 0;
    m.eof = false;
    m.nextSlot = 0;
    m.ioError = false;
    memset(m.wb, 0, sizeof(m.wb));
    m.fade = fadeInMs > 0 ? 0.0f : 1.0f;
    m.fadeStart = m.fade;
    m.fadingOut = false;
    m.durationMs = fadeInMs;
    setupMusicChannels();
    sendCmd(Cmd::Start);
    if (!m.streaming) {
        TT_LOG("audio: music startup read error");
        releaseMusicFile();
        m.ioError = false;
        return false;
    }
    m.fadeTick = osGetTime();
    return true;
}

bool playMusic(const char* path, bool loop, int fadeInMs) {
    if (!gOk || !gMusic.thread || !gMusic.ring || !path || !*path) return false;
    discardNext();

    FILE* f = fopen(path, "rb");
    if (!f) {
        TT_LOG("audio: cannot open %s", path);
        return false;
    }
    setvbuf(f, nullptr, _IONBF, 0); // fread straight into linear memory, no stdio buffer
    Track& m = gNext;
    if (!readHeader(f, path, m.hdr, m.ch)) {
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
    m.slots = slots;
    m.loop = loop;
    m.fadeInMs = fadeInMs;
    TT_LOG("audio: music %s (%lu Hz, %u ch, %d slots)", path, (unsigned long)m.hdr.sampleRate,
           unsigned(m.hdr.channels), slots);
    if (gMusic.fadingOut && gMusic.streaming) return true;
    return startNext();
}

void stopMusic(int fadeMs) {
    discardNext();
    if (!gOk || !gMusic.file) return;
    if (fadeMs <= 0 || gMusic.fade <= 0.0f || !gMusic.streaming) {
        stopMusicNow();
        return;
    }
    if (gMusic.fadingOut) return;
    gMusic.fadeStart = gMusic.fade;
    gMusic.fadingOut = true;
    gMusic.durationMs = fadeMs;
    gMusic.fadeTick = osGetTime();
}

bool musicPlaying() { return gOk && gMusic.streaming; }

void setMusicVolume(float v) {
    gMusic.volume = clamp01(v);
    if (gOk && gMusic.file) applyMusicGain();
}

void prepareSfx(const char* path) {
    if (!gOk || gStage.path[0]) return;
    gStage.queue(path);
    // The SD open alone can take 20 ms. Keep the existing incremental
    // main-thread path when there is no worker or no spare loader slot.
    if (gStage.path[0]) gStageOpen = world::AssetLoader::requestOpen(gStage.path);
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
}

static void advancePreparedSfx() {
    if (!gStage.path[0] || gStage.ready()) return;
    if (gStageOpen) {
        if (world::AssetLoader::poll(gStageOpen) == world::LoadStatus::Pending) return;
        const int fd = world::AssetLoader::takeOpen(gStageOpen);
        if (fd < 0) { cancelPreparedSfx(); return; }
        gStageOpen = world::kNoTicket;
        gStage.file = fdopen(fd, "rb");
        if (!gStage.file) { close(fd); cancelPreparedSfx(); return; }
        setvbuf(gStage.file, nullptr, _IONBF, 0);
    }
    const bool ok = gStage.advance([](const TsndHeader& h) -> uint8_t* {
        if (!validHeader(gStage.path, h) || h.channels != 1 || h.numBlocks != 1 ||
            !h.blockBytes || h.blockBytes > 256 * 1024 || h.blockBytes > kAudioBudget - gLinearUsed)
            return nullptr;
        mem::LinearGuard guard;
        // Leave room for foreground loads. Prefetch is optional on tight maps.
        if (linearSpaceFree() < h.blockBytes + 1024 * 1024) return nullptr;
        auto* data = static_cast<uint8_t*>(linearAlloc(h.blockBytes));
        if (data) gLinearUsed += h.blockBytes;
        return data;
    });
    if (!ok) cancelPreparedSfx();
    else if (gStage.ready()) DSP_FlushDataCache(gStage.data, gStage.offset);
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
    if (!gOk || !path || !*path) return kInvalidSfx;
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
            publishSfx(gSfx[id], gStage.prefix, payload);
            return id;
        }
        cancelPreparedSfx();
    }
    if (id == kInvalidSfx) {
        TT_LOG("audio: sfx table full (%d)", kMaxSfx);
        return kInvalidSfx;
    }
    FILE* f = fopen(path, "rb");
    if (!f) {
        TT_LOG("audio: cannot open %s", path);
        return kInvalidSfx;
    }
    setvbuf(f, nullptr, _IONBF, 0);
    SfxPrefix prefix;
    const TsndHeader& h = prefix.header;
    if (!readSfxPrefix(f, prefix)) {
        TT_LOG("audio: %s: truncated SFX prefix", path);
        fclose(f);
        return kInvalidSfx;
    }
    if (!validHeader(path, h)) {
        fclose(f);
        return kInvalidSfx;
    }
    if (h.channels != 1 || h.numBlocks != 1) {
        TT_LOG("audio: %s: SFX must be mono, single block", path);
        fclose(f);
        return kInvalidSfx;
    }
    uint32_t bytes = h.blockBytes;
    if (bytes > kAudioBudget - gLinearUsed && gStage.data) cancelPreparedSfx();
    if (bytes > kAudioBudget - gLinearUsed) {
        TT_LOG("audio: %s: SFX exceeds audio budget", path);
        fclose(f);
        return kInvalidSfx;
    }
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
        fclose(f);
        return kInvalidSfx;
    }
    const bool ok = fread(data, bytes, 1, f) == 1;
    fclose(f);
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
    vo.gen = (vo.gen + 1) & 0xFFFFFFu;
    if (vo.gen == 0) vo.gen = 1;
    vo.startSeq = ++gVoiceSeq;
    ndspChnWaveBufAdd(chn, &wb);
    return (VoiceHandle(vo.gen) << 8) | VoiceHandle(pick + 1);
}

void stopZoneLoops() {
    if (!gOk) return;
    cancelPreparedSfx();
    for (int v = 0; v < kNumSfxVoices; ++v)
        if (gVoices[v].sfx != kInvalidSfx && gVoices[v].loop) stopVoiceIndex(v);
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
    if (!m.file) return;
    if (m.streaming && m.durationMs > 0) {
        const u64 now = osGetTime();
        if (now < m.fadeTick) m.fadeTick = now;
        const u64 elapsed = now - m.fadeTick;
        const float t = elapsed >= u64(m.durationMs) ? 1.0f : float(elapsed) / m.durationMs;
        m.fade = m.fadingOut ? m.fadeStart * (1.0f - t) : t;
        applyMusicGain();
        if (t == 1.0f) m.durationMs = 0;
    }
    if (!m.streaming || (m.fadingOut && !m.durationMs)) {
        if (gNext.file) startNext();
        else stopMusicNow();
    }
}

size_t linearBytesUsed() { return gLinearUsed; }

uint32_t musicUnderruns() { return gMusic.underruns; }

} // namespace tt::audio
