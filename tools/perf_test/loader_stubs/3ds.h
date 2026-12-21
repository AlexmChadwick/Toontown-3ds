#pragma once
#include <cassert>
#include <cstdint>

using u8 = uint8_t;
using u16 = uint16_t;
using u32 = uint32_t;
using s32 = int32_t;
using Thread = void (*)(void*);
inline bool failLoaderThread = false;
inline Thread threadCreate(Thread entry, void*, int, int, int, bool) { return failLoaderThread ? nullptr : entry; }

struct LightLock { bool held = false; };
inline void LightLock_Init(LightLock*) {}
inline void LightLock_Lock(LightLock* l) { assert(!l->held); l->held = true; }
inline void LightLock_Unlock(LightLock* l) { assert(l->held); l->held = false; }
struct LightEvent {};
constexpr int RESET_ONESHOT = 0;
inline void LightEvent_Init(LightEvent*, int) {}
inline void LightEvent_Signal(LightEvent*) {}
inline void LightEvent_Wait(LightEvent*) { assert(false); }
