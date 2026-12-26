#pragma once
#include "ui/focus.h"

using u64 = uint64_t;
inline u64 clockMs = 0;
inline u64 osGetTime() { return clockMs; }
