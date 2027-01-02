// Exercise the real slot queue with stub models and deterministic worker steps.
#include "world/scene_model_preview.h"
#include "world/asset_loader.cpp"

#include <cassert>
#include <cstdio>

static unsigned available = 9u * 1024u * 1024u;
unsigned tt::mem::linearFreeBytes() { return available; }
void tt::crash::installForThisThread() {}
void tt::log::write(const char*, ...) {}

int main() {
    using namespace tt::world;
    SceneModelPreview job;
    tt::render::Model dst;
    auto start = [&] { return job.begin(2742, "2742.ttm", 396672); };

    assert(!start());
    assert(!AssetLoader::available() && !job.take(2742, dst));
    AssetLoader::init();
    --available;
    assert(!start());
    assert(!step());
    ++available;
    job.begin(2742, "2742.ttm", 0);
    assert(!step());
    job.begin(2742, "2742.ttm", 1024 * 1024 + 1);
    assert(!step());

    assert(start());
    assert(!job.ready(2742));
    assert(!job.take(2742, dst) && !step()); // queued at reveal
    start();
    assert(step() && job.ready(2742) && !job.ready(2520));
    assert(!job.take(2520, dst) && !job.ready(2742)); // relocation after completion
    assert(!job.take(2742, dst));
    start();
    assert(step());
    job.cancel();
    assert(!job.take(2742, dst));
    start();
    job.begin(2520, "2520.ttm", 1024 * 1024);
    assert(AssetLoader::pending() == 1 && step());
    assert(job.take(2520, dst) && !job.ready(2520) && !job.take(2520, dst));

    LoadTicket full[AssetLoader::kSlots];
    for (auto& t : full) {
        t = AssetLoader::requestModel("busy.ttm");
        assert(t);
    }
    assert(!start());
    assert(!job.take(2742, dst));
    for (auto t : full) AssetLoader::cancel(t);
    start();
    assert(step() && job.take(2742, dst));
    assert(!step() && !AssetLoader::pending());
    AssetLoader::shutdown();
    std::puts("Interior preview timing, retarget, cancellation, slot and memory checks passed");
}
