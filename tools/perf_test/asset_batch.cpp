#include "world/asset_batch.h"
#include <cassert>
#include <cstdio>
using namespace tt::world;
namespace {
LoadStatus status[2000];
int nextTicket = 0, active = 0, peak = 0, published = 0, cancelled = 0;
LoadTicket request() {
    ++active;
    if (active > peak)
        peak = active;
    status[++nextTicket] = LoadStatus::Pending;
    return nextTicket;
}
} // namespace
LoadTicket AssetLoader::requestModel(const char *) {
    return request();
}
LoadTicket AssetLoader::requestAnim(const char *) {
    return request();
}
LoadStatus AssetLoader::poll(LoadTicket ticket) {
    return status[ticket];
}
void AssetLoader::cancel(LoadTicket ticket) {
    status[ticket] = LoadStatus::Invalid;
    --active;
    ++cancelled;
}
bool AssetLoader::takeModel(LoadTicket ticket, tt::render::Model &model) {
    assert(status[ticket] == LoadStatus::Ready);
    status[ticket] = LoadStatus::Invalid;
    --active;
    ++published;
    model.ready = true;
    return true;
}
bool AssetLoader::takeAnim(LoadTicket ticket, tt::render::Anim &anim) {
    assert(status[ticket] == LoadStatus::Ready);
    status[ticket] = LoadStatus::Invalid;
    --active;
    ++published;
    anim.ready = true;
    return true;
}
// The trolley reuses both purchase destinations at the same paths on
// every trip. Exercise a repeat and an interrupted load before retrying.
static void repeatPurchase() {
    BasicAssetBatch<32> batch;
    tt::render::Model reward, room;
    for (int ride = 0; ride < 4; ++ride) {
        assert(batch.load(reward, "purchase_reward.ttm"));
        assert(batch.load(room, "purchase_room.ttm"));
        batch.pump();
        assert(active == 2);
        if (ride != 2) {
            status[nextTicket - 1] = status[nextTicket] = LoadStatus::Ready;
            batch.pump();
            assert(reward.loaded() && room.loaded());
        }
        batch.clear();
        reward.unload();
        room.unload();
        batch.pump();
        assert(active == 0 && !reward.loaded() && !room.loaded());
    }
}

static void retryGolfBall() {
    BasicAssetBatch<1> batch;
    tt::render::Model ball;
    assert(batch.loadOrRetry(ball, "golf_ball.ttm"));
    batch.pump();
    const int first = nextTicket;
    assert(batch.loadOrRetry(ball, "golf_ball.ttm"));
    batch.pump();
    assert(nextTicket == first);
    status[first] = LoadStatus::Failed;
    batch.pump();
    assert(!ball.loaded() && !batch.loading());
    assert(batch.load(ball, "golf_ball.ttm") && !batch.loading());
    assert(batch.loadOrRetry(ball, "golf_ball.ttm") && batch.loading());
    batch.pump();
    assert(nextTicket == first + 1);
    status[nextTicket] = LoadStatus::Failed;
    assert(batch.loadOrRetry(ball, "golf_ball.ttm"));
    assert(!active && batch.loading());
    batch.pump();
    assert(nextTicket == first + 2 && active == 1);
    status[nextTicket] = LoadStatus::Ready;
    assert(batch.loadOrRetry(ball, "golf_ball.ttm"));
    batch.pump();
    assert(ball.loaded() && !batch.loading());
    assert(batch.loadOrRetry(ball, "golf_ball.ttm") && !batch.loading());
    batch.clear();
}

int main() {
    AssetBatch batch;
    tt::render::Model models[160];
    tt::render::Anim anim;
    for (auto &model : models)
        assert(batch.load(model, "model.ttm"));
    assert(batch.load(models[0], "model.ttm"));
    assert(!batch.load(anim, "full.tta"));
    int frames = 0;
    while (batch.loading()) {
        batch.pump();
        assert(active <= 4);
        for (int i = 1; i <= nextTicket; ++i)
            if (status[i] == LoadStatus::Pending)
                status[i] = LoadStatus::Ready;
        assert(++frames < 100);
    }
    for (const auto &model : models)
        assert(model.ready);
    assert(published == 160 && peak == 4 && active == 0);
    batch.clear();
    assert(batch.load(anim, "clip.tta"));
    batch.pump();
    assert(active == 1);
    batch.clear();
    assert(active == 0 && cancelled == 1 && !anim.ready);
    assert(batch.load(anim, "bad.tta"));
    batch.pump();
    status[nextTicket] = LoadStatus::Failed;
    batch.pump();
    assert(!batch.loading() && active == 0 && !anim.ready);
    batch.clear();
    assert(batch.load(anim, "clip.tta"));
    batch.pump();
    status[nextTicket] = LoadStatus::Ready;
    batch.pump();
    assert(anim.ready);
    assert(batch.load(anim, "replacement.tta"));
    assert(anim.ready && batch.pending(&anim)); // still the old data
    assert(!batch.pending(&models[0]));
    batch.pump();
    assert(!anim.ready && batch.pending(&anim));
    status[nextTicket] = LoadStatus::Ready;
    batch.pump();
    assert(anim.ready && !batch.pending(&anim));
    // A head can leave the view for the whole replacement. The next draw
    // must see the published head even if a different ticket is still live.
    assert(batch.load(models[0], "old-head.ttm"));
    batch.pump();
    status[nextTicket] = LoadStatus::Ready;
    batch.pump();
    assert(batch.load(models[0], "new-head.ttm"));
    assert(batch.load(models[1], "other.ttm"));
    assert(models[0].ready && batch.pending(&models[0]));
    batch.pump();
    status[nextTicket - 1] = LoadStatus::Ready;
    batch.pump();
    assert(models[0].ready && !batch.pending(&models[0]) && batch.pending(&models[1]));
    batch.clear();
    assert(!batch.pending(&models[1]) && active == 0);
    assert(tt::render::directLoads == 0);
    // No worker at all. Both replacements must settle, even a missing file.
    assert(batch.load(models[0], "!missing.ttm"));
    assert(batch.load(anim, "clip.tta"));
    batch.finishNow();
    assert(!batch.loading() && !models[0].ready && anim.ready && tt::render::directLoads == 2);
    batch.clear();
    // One previously published model, one ready, three outstanding and two
    // not admitted. Only the five unresolved models need synchronous reads.
    const int start = nextTicket, before = published, prior = cancelled;
    for (int i = 0; i < 7; ++i)
        assert(batch.load(models[i], "street.ttm"));
    batch.pump();
    status[start + 1] = LoadStatus::Ready;
    batch.pump();
    status[start + 2] = LoadStatus::Ready;
    status[start + 3] = LoadStatus::Failed;
    assert(active == 4);
    batch.finishNow();
    batch.finishNow();
    assert(!batch.loading() && active == 0 && cancelled == prior + 3);
    assert(published == before + 2 && tt::render::directLoads == 7);
    for (int i = 0; i < 7; ++i)
        assert(models[i].ready);
    batch.clear();
    repeatPurchase();
    retryGolfBall();
    std::printf("AssetBatch 160 destinations: direct main-thread loads 160 -> 0, peak staging 4, "
                "admissions/publications spread over %d frames; cancellation/failure/full/reuse PASS; "
                "descriptor bytes %zu\n",
                frames, sizeof(batch));
}
