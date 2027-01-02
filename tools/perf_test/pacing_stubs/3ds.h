#pragma once
#include <cstdint>

using u32 = uint32_t;
using u64 = uint64_t;
using Thread = void*;
using Result = int;
constexpr u64 U64_MAX = UINT64_MAX;
constexpr u64 SYSCLOCK_ARM11 = 268123480;
inline bool R_FAILED(Result result) { return result < 0; }
inline Result mockJoinResult = 0;
inline Result threadJoin(Thread, u64) { return mockJoinResult; }
inline void threadFree(Thread) {}
void gspWaitForAnyEvent();
u64 svcGetSystemTick();
