#pragma once
#include <cassert>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <thread>

using u8 = uint8_t;
using u16 = uint16_t;
using u32 = uint32_t;
using u64 = uint64_t;
using s64 = int64_t;
using Result = int;
constexpr bool R_FAILED(Result r) { return r < 0; }
constexpr int MEMPERM_READWRITE = 3;
struct MemInfo { u32 base_addr, size, perm; };
struct PageInfo {};
inline bool mapped = true, firmware = true, failAlloc = false, failThread = false;
inline bool dsp = false, locked = false, timeoutJoin = false;
inline u64 clockMs = 1000;
inline u64 osGetTime() { return clockMs; }
inline Result svcQueryMemory(MemInfo* m, PageInfo*, u32 addr) {
    *m = {addr, 0x80000, MEMPERM_READWRITE};
    return mapped ? 0 : -1;
}

using Thread = std::thread*;
inline Thread threadCreate(void (*fn)(void*), void* arg, int, int, int, bool) {
    return failThread ? nullptr : new std::thread(fn, arg);
}
struct LightEvent {
    std::mutex mutex;
    std::condition_variable ready;
    bool signaled = false;
};
constexpr int RESET_ONESHOT = 0;
inline void LightEvent_Clear(LightEvent* e) {
    std::lock_guard guard(e->mutex);
    e->signaled = false;
}
inline void LightEvent_Init(LightEvent* e, int) { LightEvent_Clear(e); }
inline void LightEvent_Signal(LightEvent* e) {
    std::lock_guard guard(e->mutex);
    e->signaled = true;
    e->ready.notify_one();
}
inline void LightEvent_Wait(LightEvent* e) {
    std::unique_lock guard(e->mutex);
    e->ready.wait(guard, [&]{ return e->signaled; });
    e->signaled = false;
}
// Hold DSP playback still between commands.
inline void LightEvent_WaitTimeout(LightEvent* e, s64) { LightEvent_Wait(e); }

enum { NDSP_WBUF_FREE, NDSP_WBUF_QUEUED, NDSP_WBUF_PLAYING, NDSP_WBUF_DONE };
enum { NDSP_FORMAT_MONO_ADPCM, NDSP_FORMAT_MONO_PCM16, NDSP_INTERP_LINEAR,
       NDSP_INTERP_POLYPHASE, NDSP_OUTPUT_STEREO };
struct ndspAdpcmData { u16 index; int16_t history0, history1; };
struct ndspWaveBuf {
    const void* data_vaddr;
    u32 nsamples;
    ndspAdpcmData* adpcm_data;
    bool looping;
    u8 status;
};
struct Channel {
    ndspWaveBuf* queue[8]{};
    int count = 0;
    float left = 0, right = 0, rate = 0;
};
inline Channel channels[10];
inline Channel& channel(int i) {
    assert(dsp && i >= 0 && i < 10);
    return channels[i];
}
inline Result ndspInit() { assert(!dsp); dsp = firmware; return dsp ? 0 : -1; }
inline void ndspExit() {
    assert(dsp);
    for (auto& c : channels) assert(!c.count);
    dsp = false;
}
inline void ndspSetOutputMode(int) { assert(dsp); }
inline void ndspSetMasterVol(float) { assert(dsp); }
inline void ndspChnWaveBufClear(int i) {
    auto& c = channel(i);
    while (c.count) c.queue[--c.count]->status = NDSP_WBUF_DONE;
}
inline void ndspChnReset(int i) { assert(!channel(i).count); channel(i) = {}; }
inline void ndspChnSetMix(int i, float* mix) {
    channel(i).left = mix[0];
    channel(i).right = mix[1];
}
inline void ndspChnSetRate(int i, float rate) { channel(i).rate = rate; }
inline void ndspChnSetInterp(int i, int) { channel(i); }
inline void ndspChnSetFormat(int i, int) { channel(i); }
inline void ndspChnSetAdpcmCoefs(int i, u16*) { channel(i); }
inline void ndspChnSetPaused(int i, bool) { channel(i); }
inline bool ndspChnIsPlaying(int i) { return channel(i).count != 0; }
inline void ndspChnWaveBufAdd(int i, ndspWaveBuf* wb) {
    auto& c = channel(i);
    assert(c.count < 8 && wb && wb->data_vaddr && wb->nsamples && !wb->status);
    c.queue[c.count++] = wb;
    wb->status = NDSP_WBUF_QUEUED;
}
inline void DSP_FlushDataCache(void* data, size_t n) { assert(dsp && data && n); }
inline void* linearAlloc(size_t n) { assert(locked && n); return failAlloc ? nullptr : malloc(n); }
inline unsigned linearSpaceFree() { assert(locked); return 1 << 24; }
inline void linearFree(void* data) {
    assert(locked && data);
    for (auto& c : channels)
        for (int j = 0; j < c.count; ++j) assert(c.queue[j]->data_vaddr != data);
    free(data);
}
