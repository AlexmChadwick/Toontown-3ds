// What the panels call outside drawing: the clock, memory, the profiler, sound and the loader.
#include <3ds.h>
#include <citro2d.h>

#include "audio/audio.h"
#include "core/memory.h"
#include "core/profile.h"
#include "world/asset_loader.h"

extern "C" {
// A fixed clock: pulses and blinks look the same in every run.
u64 osGetTime() { return 1000; }
u32 vramSpaceFree() { return 0; }
void C2D_TargetClear(C3D_RenderTarget*, u32) {}
}

namespace tt {
namespace mem {
HeapReport heapReport() { return {}; }
void linearLock() {}
void linearUnlock() {}
unsigned linearFreeBytes() { return 0; }
} // namespace mem
namespace prof {
const char* name(Section) { return ""; }
float avgMs(Section) { return 0; }
float totalAvgMs() { return 0; }
float busyAvgMs() { return 0; }
} // namespace prof
namespace audio {
void setMusicVolume(float) {}
void setMasterVolume(float) {}
} // namespace audio
namespace world {
// No background loader: every atlas loads when it is first drawn.
bool AssetLoader::takeModel(LoadTicket, render::Model&) { return false; }
void AssetLoader::cancel(LoadTicket) {}
} // namespace world
} // namespace tt
