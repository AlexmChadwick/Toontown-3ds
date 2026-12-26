#pragma once
#include <cstdint>

using u32 = uint32_t;
using s64 = int64_t;
using Handle = int;
using ResourceLimitType = int;
using MemPerm = int;
using LightLock = int;
constexpr int CUR_PROCESS_HANDLE = 1, RESLIMIT_COMMIT = 2, MEMOP_ALLOC = 3, MEMOP_ALLOC_LINEAR = 4;
constexpr int MEMPERM_READ = 1, MEMPERM_WRITE = 2;
constexpr u32 OS_HEAP_AREA_BEGIN = 0x08000000, OS_MAP_AREA_BEGIN = 0, OS_MAP_AREA_END = 0;
inline bool R_SUCCEEDED(int result) { return result >= 0; }
inline bool R_FAILED(int result) { return result < 0; }
inline void LightLock_Init(int*) {}
inline void LightLock_Lock(int*) {}
inline void LightLock_Unlock(int*) {}
inline unsigned linearSpaceFree() { return 0; }
inline int svcGetResourceLimit(Handle*, int) { return 0; }
inline void svcCloseHandle(Handle) {}
int svcGetResourceLimitLimitValues(s64*, Handle, int*, int);
int svcGetResourceLimitCurrentValues(s64*, Handle, int*, int);
int svcControlMemory(u32*, u32, int, u32, int, MemPerm);
