#pragma once

#include <cstdint>

#ifdef __3DS__
#include <3ds.h>
#else
// Host tests (tools/padnav_test): the libctru key bits the focus model uses.
#ifndef KEY_A
#define KEY_A       (1u << 0)
#define KEY_B       (1u << 1)
#define KEY_SELECT  (1u << 2)
#define KEY_START   (1u << 3)
#define KEY_DRIGHT  (1u << 4)
#define KEY_DLEFT   (1u << 5)
#define KEY_DUP     (1u << 6)
#define KEY_DDOWN   (1u << 7)
#define KEY_R       (1u << 8)
#define KEY_L       (1u << 9)
#define KEY_X       (1u << 10)
#define KEY_Y       (1u << 11)
#define KEY_TOUCH   (1u << 20)
#endif
typedef uint32_t u32;
typedef uint8_t u8;
struct circlePosition {
    int16_t dx = 0, dy = 0;
};
struct touchPosition {
    uint16_t px;
    uint16_t py;
};
#endif
