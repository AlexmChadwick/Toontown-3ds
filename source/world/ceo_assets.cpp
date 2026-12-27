#include "world/ceo_assets.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include "core/log.h"
#include "world/boss_budget.h"

namespace tt::world {

namespace {

constexpr const char* kDirectory = "sdmc:/3ds/toontown3ds/data/boss/";

const char* const kNames[] = {
    "ceo_legs", "ceo_torso", "ceo_head", "ceo_treads", "ceo_arena", "ceo_table",
    "ceo_pitcher", "ceo_food", "ceo_ball", "ceo_putter", "ceo_club", "ceo_gear"
};

bool modelBudgets(BossDoors& doors) {
    BossBudget budget(kCeoClipLimit);
    for (const char* name : kNames) {
        char path[160];
        std::snprintf(path, sizeof(path), "%s%s.ttm", kDirectory, name);
        if (!budget.addModel(path)) return false;
    }
    doors.prepare(budget, "bb");
    return true;
}

} // namespace

CeoAssets::~CeoAssets() {
    release();
}

void CeoAssets::release() {
    if (modelTicket_) {
        AssetLoader::cancel(modelTicket_);
    }
    modelTicket_ = 0;

    for (int part = 0; part < 4; ++part) {
        if (clipTickets_[part]) {
            AssetLoader::cancel(clipTickets_[part]);
        }
        clipTickets_[part] = 0;
        animations[part].unload();
    }
    for (render::Model& model : models) {
        model.unload();
    }
    doors.release();
    collision.unload();

    ready_ = false;
    failed_ = false;
    checked_ = false;
    modelIndex_ = 0;
    currentClip[0] = '\0';
    pendingClip_[0] = '\0';
    clipTime = 0.0f;
}

void CeoAssets::pump(const char* clip) {
    if (failed_) {
        return;
    }
    if (!checked_) {
        checked_ = true;
        failed_ = !AssetLoader::available() || !modelBudgets(doors);
        if (failed_) {
            TT_LOG("CEO: model header or aggregate memory budget rejected");
            return;
        }
    }
    if (!ready_) {
        if (modelTicket_) {
            const LoadStatus status = AssetLoader::poll(modelTicket_);
            if (status == LoadStatus::Pending) {
                return;
            }
            if (status != LoadStatus::Ready || !AssetLoader::takeModel(modelTicket_, models[modelIndex_])) {
                AssetLoader::cancel(modelTicket_);
                modelTicket_ = 0;
                failed_ = true;
                return;
            }
            modelTicket_ = 0;
            ++modelIndex_;
        }
        if (modelIndex_ < kModels) {
            char path[160];
            std::snprintf(path, sizeof(path), "%s%s.ttm", kDirectory, kNames[modelIndex_]);
            modelTicket_ = AssetLoader::requestModel(path);
            return;
        }

        char path[160];
        std::snprintf(path, sizeof(path), "%sceo_arena.ttc", kDirectory);
        if (!collision.load(path)) {
            failed_ = true;
            return;
        }

        std::snprintf(path, sizeof(path), "%sceo_scene.bin", kDirectory);
        FILE* file = std::fopen(path, "rb");
        char magic[4] = {};
        uint16_t version = 0;
        uint16_t count = 0;
        bool valid = file && std::fread(magic, 1, 4, file) == 4 && !std::memcmp(magic, "BES1", 4) &&
            std::fread(&version, 2, 1, file) == 1 && version == 1 &&
            std::fread(&count, 2, 1, file) == 1 && count == kCeoTables &&
            std::fread(&layout, sizeof(layout), 1, file) == 1;
        if (file) {
            std::fclose(file);
        }

        // Read as bytes so no pointer arithmetic crosses a layout subobject.
        const auto* bytes = reinterpret_cast<const unsigned char*>(&layout);
        for (size_t offset = 0; offset < sizeof(layout); offset += sizeof(float)) {
            float value = 0.0f;
            std::memcpy(&value, bytes + offset, sizeof(value));
            valid &= std::isfinite(value) && std::fabs(value) < 10000.0f;
        }
        if (!valid) {
            failed_ = true;
            return;
        }

        doors.load();
        ready_ = true;
        TT_LOG("CEO: models/collision loaded, four-part clip cap %lu", static_cast<unsigned long>(kCeoClipLimit));
    }

    if (!pendingClip_[0] && std::strcmp(currentClip, clip)) {
        if (!bossClipFits(kDirectory, kNames, clip, models, kCeoClipLimit)) {
            failed_ = true;
            TT_LOG("CEO: missing, malformed or over-budget clip %s", clip);
        } else {
            std::snprintf(pendingClip_, sizeof(pendingClip_), "%s", clip);
        }
    }
    if (!pendingClip_[0]) {
        return;
    }

    bool ready = true;
    for (int part = 0; part < 4; ++part) {
        if (!clipTickets_[part]) {
            char path[160];
            std::snprintf(path, sizeof(path), "%s%s_%s.tta", kDirectory, kNames[part], pendingClip_);
            clipTickets_[part] = AssetLoader::requestAnim(path);
        }
        const LoadStatus status = AssetLoader::poll(clipTickets_[part]);
        if (status == LoadStatus::Failed || (clipTickets_[part] && status == LoadStatus::Invalid)) {
            for (LoadTicket& ticket : clipTickets_) {
                if (ticket) {
                    AssetLoader::cancel(ticket);
                }
                ticket = 0;
            }
            failed_ = true;
            return;
        }
        ready &= (status == LoadStatus::Ready);
    }
    if (!ready) {
        return;
    }

    for (int part = 0; part < 4; ++part) {
        animations[part].unload();
        AssetLoader::takeAnim(clipTickets_[part], animations[part]);
        clipTickets_[part] = 0;
    }
    std::snprintf(currentClip, sizeof(currentClip), "%s", pendingClip_);
    pendingClip_[0] = '\0';
    clipTime = 0.0f;
}

} // namespace tt::world
