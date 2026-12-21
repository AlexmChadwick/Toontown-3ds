#pragma once
#include "core/log.h"
#include "world/asset_loader.h"
#include <cstdio>
#include <cstring>
namespace tt::world {
// Main-thread descriptors only. Shared AssetLoader owns all IO and staging.
// Publish exclusively after the GPU fence; destinations outlive this batch.
template <int Capacity> class BasicAssetBatch {
public:
    static constexpr int kCapacity = Capacity;
    static constexpr int kActive = 4;
    bool load(render::Model &model, const char *path) {
        return add(&model, nullptr, path);
    }
    // Explicit event-driven retries only. Ordinary per-frame lookups must
    // not requeue a missing file forever.
    bool loadOrRetry(render::Model &model, const char *path) {
        return add(&model, nullptr, path, true);
    }
    bool load(render::Anim &anim, const char *path) {
        return add(nullptr, &anim, path);
    }
    void clear() {
        for (int i = 0; i < count_; ++i)
            if (jobs_[i].ticket)
                AssetLoader::cancel(jobs_[i].ticket);
        count_ = remaining_ = 0;
    }
    bool loading() const {
        return remaining_ > 0;
    }
    // At a frame fence only. If the worker is unavailable or starved, keep
    // completed work and resolve the remaining destinations from disk. A
    // cancelled in-flight read owns independent staging until it returns.
    void finishNow() {
        for (int i = 0; i < count_; ++i) {
            Job &job = jobs_[i];
            if (job.done)
                continue;
            if (!job.ticket || AssetLoader::poll(job.ticket) != LoadStatus::Ready || !take(job)) {
                if (job.ticket)
                    AssetLoader::cancel(job.ticket);
                if (!(job.model ? job.model->load(job.path) : job.anim->load(job.path)))
                    TT_LOG("assets: batch failed %s", job.path);
            }
            job.ticket = 0;
            job.done = true;
        }
        remaining_ = 0;
    }
    // A replacement destination can still contain its previous data until
    // pump admits it at the GPU fence. loaded() alone cannot identify it.
    bool pending(const void *destination) const {
        if (!destination || !loading())
            return false;
        for (int i = 0; i < count_; ++i) {
            const Job &job = jobs_[i];
            if (job.model == destination || job.anim == destination)
                return !job.done;
        }
        return false;
    }
    void pump() {
        if (!loading())
            return;
        int active = 0;
        for (int i = 0; i < count_; ++i) {
            Job &job = jobs_[i];
            if (!job.ticket)
                continue;
            const auto status = AssetLoader::poll(job.ticket);
            if (status == LoadStatus::Pending) {
                ++active;
                continue;
            }
            if (status != LoadStatus::Ready || !take(job)) {
                AssetLoader::cancel(job.ticket);
                TT_LOG("assets: batch failed %s", job.path);
            }
            job.ticket = 0;
            job.done = true;
            --remaining_;
        }
        // Bound admissions as well as publications. Never fill all shared slots.
        for (int i = 0; i < count_ && active < kActive; ++i) {
            Job &job = jobs_[i];
            if (job.done || job.ticket)
                continue;
            // Discard a replaced destination only at the fence, before its new
            // IO starts; replacement does not double its resident GPU memory.
            if (job.model && job.model->loaded())
                job.model->unload();
            if (job.anim && job.anim->loaded())
                job.anim->unload();
            job.ticket = job.model ? AssetLoader::requestModel(job.path) : AssetLoader::requestAnim(job.path);
            if (!job.ticket)
                break;
            ++active;
        }
    }

private:
    struct Job {
        render::Model *model = nullptr;
        render::Anim *anim = nullptr;
        LoadTicket ticket = 0;
        bool done = false;
        char path[112] = {};
    };
    static bool take(Job &job) {
        return job.model ? AssetLoader::takeModel(job.ticket, *job.model)
                         : AssetLoader::takeAnim(job.ticket, *job.anim);
    }
    bool add(render::Model *model, render::Anim *anim, const char *path, bool retry = false) {
        for (int i = 0; i < count_; ++i) {
            Job &previous = jobs_[i];
            if (previous.model != model || previous.anim != anim)
                continue;
            if (!std::strcmp(previous.path, path)) {
                if (retry && previous.ticket && AssetLoader::poll(previous.ticket) == LoadStatus::Failed) {
                    // The event can precede this frame's pump. The outstanding
                    // job is still counted, so only release its failed ticket.
                    AssetLoader::cancel(previous.ticket);
                    previous.ticket = 0;
                } else if (retry && previous.done && model && !model->loaded()) {
                    previous.done = false;
                    ++remaining_;
                }
                return true;
            }
            if (std::strlen(path) >= sizeof(previous.path))
                return false;
            if (previous.ticket)
                AssetLoader::cancel(previous.ticket);
            previous.ticket = 0;
            if (previous.done)
                ++remaining_;
            previous.done = false;
            std::snprintf(previous.path, sizeof(previous.path), "%s", path);
            return true;
        }
        if (count_ == kCapacity || std::strlen(path) >= sizeof(Job::path))
            return false;
        Job &job = jobs_[count_++];
        job = Job{};
        job.model = model;
        job.anim = anim;
        std::snprintf(job.path, sizeof(job.path), "%s", path);
        ++remaining_;
        return true;
    }
    Job jobs_[kCapacity];
    int count_ = 0;
    int remaining_ = 0;
};
using AssetBatch = BasicAssetBatch<160>;
} // namespace tt::world
