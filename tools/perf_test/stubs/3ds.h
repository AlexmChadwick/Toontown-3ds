#pragma once
#include "ui/focus.h" // Share the host key bits and touchPosition with the pad tables.

using u16 = uint16_t;

using s16 = int16_t;
struct circlePosition {
    s16 dx = 0, dy = 0;
};
