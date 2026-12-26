#pragma once
#include <3ds.h>

namespace tt::gpu {
inline bool joinBounded(Thread t, const char*) {
    if (timeoutJoin) return false;
    t->join();
    delete t;
    return true;
}
}
