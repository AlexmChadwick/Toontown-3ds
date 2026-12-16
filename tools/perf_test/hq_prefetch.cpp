// Run from the repo root. Compare the exact stream seen by the model reader
// against the original baked files, including a reveal after any pump.
#include "world/hq_prefetch.h"
#include <cassert>
#include <climits>
#include <unistd.h>

using namespace tt::world;

struct Probe {
    bool staged = false;
    bool direct = false;
    bool reject = false;
    const char* expected;

    bool loadFrom(FILE* stream, int offset, const char* path) {
        assert(!std::strcmp(path, expected) && !offset && stream);
        assert(fileno(stream) == -1); // reopening the file would mask a failed snapshot
        assert(std::ftell(stream) == 0 && std::fseek(stream, 0, SEEK_END) == 0);
        const long size = std::ftell(stream);
        assert(size > 0 && size <= 12 * 1024);
        std::rewind(stream);
        FILE* original = std::fopen(path, "rb");
        assert(original);
        for (long n = 0; n < size; ++n) assert(std::fgetc(stream) == std::fgetc(original));
        assert(std::fgetc(original) == EOF && std::fgetc(stream) == EOF);
        std::fclose(original);
        staged = true;
        return !reject;
    }
    bool load(const char* path) {
        assert(!std::strcmp(path, expected));
        direct = true;
        return true;
    }
};

static void check(HqPrefetch& prep, const HqDoor& door, int part, bool staged, bool reject = false) {
    const char* names[] = {"right", "left", "hole_right", "hole_left"};
    char path[96];
    std::snprintf(path, sizeof(path), "romfs:/baked/hq_doors/%s_%d_%s.ttm", door.hq, door.n, names[part]);
    Probe probe{false, false, reject, path};
    assert(prep.load(probe, door, part));
    assert(probe.staged == staged && probe.direct == (!staged || reject));
}

int main() {
    char dir[] = "/tmp/tt-hq.XXXXXX", root[PATH_MAX];
    assert(realpath("romfs", root) && mkdtemp(dir) && !chdir(dir));
    assert(!symlink(root, "romfs:"));
    const auto* a = hqAnchor("tb42:toon_landmark_hqTT_DNARoot/door_0");
    const auto* b = hqAnchor("sz20:toon_landmark_hqTT_DNARoot/door_1");
    assert(a && b && a->n == 0 && b->n == 1);
    assert(!hqAnchor("tb42:toon_landmark_hqTT_DNARoot/door_0_door_origin"));
    assert(!hqAnchor("tb42:toon_landmark_hqTT_DNARoot/door_2"));
    for (int frames = 0; frames <= 9; ++frames) {
        HqPrefetch prep;
        prep.prepare(a, b);
        for (int i = 0; i < frames; ++i) prep.pump();
        for (int i = 0; i < 8; ++i) check(prep, i % 2 ? *b : *a, i / 2, i + 1 < frames);
    }
    HqPrefetch prep;
    for (const auto& d : kHqDoors) {
        prep.prepare(d.n == 0 ? &d : nullptr, d.n == 1 ? &d : nullptr);
        for (int i = 0; i < 9; ++i) prep.pump();
        for (int part = 0; part < 4; ++part) check(prep, d, part, d.flat);
    }
    prep.prepare(a, b);
    for (int i = 0; i < 9; ++i) prep.pump();
    for (int trip = 0; trip < 8; ++trip) {
        prep.pause();
        prep.prepare(a, b);
        // No pumps or file reads between trips, even for the used leaves.
        for (int part = 0; part < 4; ++part) {
            check(prep, *a, part, true);
            check(prep, *b, part, true);
        }
    }
    check(prep, *a, 0, true, true); // rejected staged decode retries ordinary loading
    check(prep, *a, 0, false);
    prep.pause();
    prep.pump();
    prep.prepare(a, b);
    check(prep, *b, 0, true); // unused side retained on return from HQ
    prep.prepare(&kHqDoors[4], &kHqDoors[5]);
    check(prep, *a, 1, false); // stale bytes were discarded
    assert(!unlink("romfs:"));
    prep.pump();
    prep.pump(); // failed open leaves the direct loader available
    check(prep, kHqDoors[4], 0, false);
    FILE* oversized = std::fopen("oversized", "wb");
    assert(oversized && !std::fseek(oversized, 12 * 1024, SEEK_SET));
    assert(std::fputc(0, oversized) != EOF && !std::fclose(oversized));
    tt::data::SnapshotBytes bounded;
    assert(!bounded.read("oversized", 12 * 1024));
    assert(bounded.read("oversized"));
    bounded.reset();
    assert(!truncate("oversized", 256 * 1024 + 1));
    assert(!bounded.read("oversized", 512 * 1024));
    assert(!unlink("oversized"));
    assert(!chdir("/") && !rmdir(dir));
}
