#pragma once

#include "core/read_snapshot.h"
#include "world/hq_doors.h"
#include "world/place_points.h"

namespace tt::world {

// Only the numbered anchors own a movie. The _door_origin aliases and
// closed doors painted by the static mesh do not need extra geometry.
static inline const HqDoor* hqAnchor(const char* name) {
    constexpr char prefix[] = ":toon_landmark_";
    constexpr char suffix[] = "_DNARoot/door_";
    const char* hq = std::strstr(name, prefix);
    if (!hq) return nullptr;
    hq += sizeof(prefix) - 1;
    const char* end = std::strstr(hq, suffix);
    if (!end) return nullptr;
    const char* number = end + sizeof(suffix) - 1;
    if ((*number != '0' && *number != '1') || number[1]) return nullptr;
    const auto len = static_cast<size_t>(end - hq);
    for (const auto& d : kHqDoors)
        if (d.n == *number - '0' && std::strlen(d.hq) == len && !std::strncmp(hq, d.hq, len)) return &d;
    return nullptr;
}

// At most 96 KiB of ordinary heap per kit. A destination preview may
// coexist with the current kit. Without one, pump one small snapshot per
// covered frame. GPU uploads stay at their original call sites.
class HqPrefetch {
public:
    static constexpr int kParts = 4;

    // Worker only, on a fresh kit. A static (non-flat) side still identifies
    // the pair, but needs no animated parts. Ignore door_origin aliases.
    bool preparePreview(const PlacePoints& points) {
        if (doors_[0] || doors_[1]) return false;
        const HqDoor* pair[2]{};
        for (int i = 0; i < points.count; ++i) {
            const auto* door = hqAnchor(points.points[i].name);
            if (!door) continue;
            if (pair[door->n]) return false;
            pair[door->n] = door;
        }
        if (!pair[0] || !pair[1] || std::strcmp(pair[0]->hq, pair[1]->hq)) return false;
        prepare(pair[0], pair[1]);
        while (next_ < 2 * kParts) pump();
        if (complete()) return true;
        prepare(nullptr, nullptr);
        pause();
        return false;
    }

    // Main thread after joining and selecting the actual doors with prepare().
    // Validate the entire kit before touching the current cover or pump cursor.
    bool takePrepared(HqPrefetch& source) {
        if (&source == this || !sameDoor(doors_[0], source.doors_[0]) ||
            !sameDoor(doors_[1], source.doors_[1]) || !source.complete()) return false;
        for (int i = 0; i < 2; ++i) {
            if (!doors_[i]->flat) continue;
            for (int p = 0; p < kParts; ++p) {
                parts_[i][p].reset();
                parts_[i][p].take(source.parts_[i][p]);
            }
        }
        pause();
        source.prepare(nullptr, nullptr);
        source.pause();
        return true;
    }

    void prepare(const HqDoor* front, const HqDoor* back) {
        const HqDoor* requested[] = {front, back};
        for (int i = 0; i < 2; ++i) {
            const auto* door = requested[i];
            if (!sameDoor(doors_[i], door)) {
                for (auto& part : parts_[i]) part.reset();
            }
            doors_[i] = door;
        }
        // The first pump shares a frame with opening the destination.
        next_ = -1;
    }

    void pause() { next_ = 2 * kParts; }

    void pump() {
        if (next_ < 0) {
            next_ = 0;
            return;
        }
        while (next_ < 2 * kParts) {
            const int index = next_++;
            const int side = index % 2, part = index / 2;
            if (!doors_[side] || !doors_[side]->flat) continue;
            char path[96];
            pathFor(path, *doors_[side], part);
            auto& bytes = parts_[side][part];
            if (bytes.matches(path)) continue;
            bytes.read(path, 12 * 1024);
            return;
        }
    }

    template<class Model>
    bool load(Model& model, const HqDoor& door, int part) {
        char path[96];
        pathFor(path, door, part);
        auto& bytes = parts_[door.n][part];
        if (bytes.matches(path)) {
            // A street and its playground share the same immutable door
            // kit. Do not compete with scenery for file reads on every exit.
            if (bytes.revisit(path, [&](FILE* stream) { return model.loadFrom(stream, 0, path); }))
                return true;
            bytes.reset();
        }
        return model.load(path);
    }

private:
    // Each translation unit can have its own copy of the generated table.
    static bool sameDoor(const HqDoor* a, const HqDoor* b) {
        if (!a || !b) return !a && !b;
        return a->n == b->n && a->flat == b->flat && !std::strcmp(a->hq, b->hq);
    }

    bool complete() const {
        if (!doors_[0] || !doors_[1] || std::strcmp(doors_[0]->hq, doors_[1]->hq)) return false;
        for (int i = 0; i < 2; ++i) {
            if (doors_[i]->n != i) return false;
            if (!doors_[i]->flat) continue;
            for (int p = 0; p < kParts; ++p) {
                char path[96];
                pathFor(path, *doors_[i], p);
                if (!parts_[i][p].matches(path)) return false;
            }
        }
        return true;
    }

    static void pathFor(char (&path)[96], const HqDoor& door, int part) {
        static const char* const names[kParts] = {"right", "left", "hole_right", "hole_left"};
        std::snprintf(path, sizeof(path), "romfs:/baked/hq_doors/%s_%d_%s.ttm", door.hq, door.n, names[part]);
    }

    int next_ = 2 * kParts;
    const HqDoor* doors_[2]{};
    data::SnapshotBytes parts_[2][kParts];
};

} // namespace tt::world
