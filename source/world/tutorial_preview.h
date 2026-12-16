#pragma once

#include <cstdio>
#include "core/memory.h"
#include "world/asset_loader.h"

namespace tt::world {

// A new avatar has a short wait between choosing Play and receiving
// the authoritative tutorial assignment. Never infer that assignment
// from the preview. The server may return a different Toon or location.
class TutorialPreview {
public:
    static constexpr int kClips = 6;
    inline static constexpr const char* kNames[kClips] = {"neutral", "run", "left-point-start", "left-point",
                                                          "right-point-start", "right-point"};

    void begin(bool female) {
        cancel();
        // Both shipped sets are under 1 MiB. Allow a further MiB for
        // the shop interior that may still be in flight.
        if (!AssetLoader::available() || mem::linearFreeBytes() < 10u * 1024 * 1024) return;
        female_ = female;
        char path[96];
        pathFor(path, female, -1);
        model_ = AssetLoader::requestModel(path);
        if (!model_) return;
        for (int i = 0; i < kClips; ++i) {
            pathFor(path, female, i);
            clips_[i] = AssetLoader::requestAnim(path);
            if (!clips_[i]) break;
        }
    }

    bool takeModel(bool female, render::Model& model) {
        if (female != female_ || !model_ || !AssetLoader::takeModel(model_, model)) {
            cancel();
            return false;
        }
        model_ = kNoTicket;
        return true;
    }

    bool takeClip(int i, render::Anim& clip) {
        if (!clips_[i] || !AssetLoader::takeAnim(clips_[i], clip)) return false;
        clips_[i] = kNoTicket;
        return true;
    }

    void cancel() {
        if (model_) AssetLoader::cancel(model_);
        model_ = kNoTicket;
        for (auto& t : clips_) {
            if (t) AssetLoader::cancel(t);
            t = kNoTicket;
        }
    }

    static void pathFor(char (&path)[96], bool female, int clip) {
        std::snprintf(path, sizeof(path), "sdmc:/3ds/toontown3ds/data/chars/%s_800%s%s.%s",
                      female ? "minnie" : "mickey", clip < 0 ? "" : "_", clip < 0 ? "" : kNames[clip],
                      clip < 0 ? "ttm" : "tta");
    }

private:
    LoadTicket model_ = kNoTicket, clips_[kClips]{};
    bool female_ = false;
};

} // namespace tt::world
