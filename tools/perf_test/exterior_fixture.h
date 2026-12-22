#pragma once
#include <citro3d.h>
#include <citro2d.h>
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

#ifndef RECORD_EXTERIORS
struct C3D_FogLut {};
struct C3D_RenderTarget {};
struct shaderProgram_s {};
struct DVLB_s {};
void Mtx_Identity(C3D_Mtx*);
#endif
u64 osGetTime();
void Mtx_Translate(C3D_Mtx*, float, float, float, bool);
void Mtx_RotateZ(C3D_Mtx*, float, bool);
void C2D_TextBufDelete(C2D_TextBuf);
C2D_TextBuf C2D_TextBufNew(unsigned);
void C2D_TextGetDimensions(const C2D_Text*, float, float, float*, float*);
constexpr int C2D_WithColor = 1;
u32 C2D_Color32f(float, float, float, float);
void C2D_DrawText(const C2D_Text*, int, float, float, float, float, float, u32);

#define private public
#include "render/model.h"
#include "world/cog_buildings.h"
#include "core/read_snapshot.h"
#undef private
namespace tt::render {
static bool failAllocation;
static void* malloc(size_t n) {
    if (failAllocation) { failAllocation = false; return nullptr; }
    return std::malloc(n);
}
}
#include "model_host.h"
#include "world/asset_loader.h"
#include "world/cog_buildings.cpp"

void tt::world::AssetLoader::cancel(tt::world::LoadTicket) {
    assert(false && "geometry replay has no queued asset tickets");
}

using tt::render::Model;
using tt::render::ModelStaging;
using tt::world::CogBuildings;

static void geometry(Model& model, const std::string& path) {
    FILE* f = fopen(path.c_str(), "rb");
    assert(f && !fseek(f, 0, SEEK_END));
    ModelStaging job;
    assert(job.read(f, 0, ftell(f), nullptr, true));
    fclose(f);
    job.numTextures_ = 0;
    while (job.pump(model, 10000) == ModelStaging::Result::Pending) {}
    assert(model.loaded());
}
