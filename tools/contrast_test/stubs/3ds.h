#pragma once

#include <cstdint>

using u8 = uint8_t;
using u16 = uint16_t;
using u32 = uint32_t;
using u64 = uint64_t;
using s16 = int16_t;
using s32 = int32_t;

#ifndef TT_TOUCHPOSITION_DEFINED
#define TT_TOUCHPOSITION_DEFINED
struct touchPosition {
    u16 px = 0, py = 0;
};
#endif

#ifndef KEY_A
#define KEY_A (1u << 0)
#define KEY_B (1u << 1)
#define KEY_SELECT (1u << 2)
#define KEY_START (1u << 3)
#define KEY_DRIGHT (1u << 4)
#define KEY_DLEFT (1u << 5)
#define KEY_DUP (1u << 6)
#define KEY_DDOWN (1u << 7)
#define KEY_R (1u << 8)
#define KEY_L (1u << 9)
#define KEY_X (1u << 10)
#define KEY_Y (1u << 11)
#define KEY_TOUCH (1u << 20)
#endif

u64 osGetTime();
