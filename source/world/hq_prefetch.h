#pragma once

#include "core/read_snapshot.h"
#include "world/hq_doors.h"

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

// Both entrances together use at most 96 KiB of ordinary heap. Take one
// small snapshot per covered frame and leave GPU uploads at their original
// call sites. A short loading card never has to wait for optional reads.
class HqPrefetch {
public:
    static constexpr int kParts = 4;

    void prepare(const HqDoor* front, const HqDoor* back) {
        const HqDoor* requested[] = {front, back};
        for (int i = 0; i < 2; ++i) {
            const auto* door = requested[i];
            if (door && !door->flat) door = nullptr;
            if (doors_[i] != door) {
                for (auto& part : parts_[i]) part.reset();
                doors_[i] = door;
            }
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
            if (!doors_[side]) continue;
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
    static void pathFor(char (&path)[96], const HqDoor& door, int part) {
        static const char* const names[kParts] = {"right", "left", "hole_right", "hole_left"};
        std::snprintf(path, sizeof(path), "romfs:/baked/hq_doors/%s_%d_%s.ttm", door.hq, door.n, names[part]);
    }

    int next_ = 2 * kParts;
    const HqDoor* doors_[2]{};
    data::SnapshotBytes parts_[2][kParts];
};

} // namespace tt::world
