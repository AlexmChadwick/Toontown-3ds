#pragma once

#include "3ds.h"

enum GPU_SCISSORMODE {
    GPU_SCISSOR_DISABLE = 0,
    GPU_SCISSOR_NORMAL = 1,
};

void C3D_SetScissor(GPU_SCISSORMODE, u32, u32, u32, u32);
