// newlib's lock types, which libctru's synchronization.h needs and glibc lacks.
#pragma once
#include <cstdint>

typedef int32_t _LOCK_T;
typedef struct {
    _LOCK_T lock;
    uint32_t thread_tag;
    uint32_t counter;
} _LOCK_RECURSIVE_T;
