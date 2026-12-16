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

static void verifyPreview(const PlacePoints& anchors) {
    const HqDoor* pair[2]{};
    for (int i = 0; i < anchors.count; ++i) {
        if (const auto* door = hqAnchor(anchors.points[i].name)) pair[door->n] = door;
    }
    HqPrefetch owner;
    {
        HqPrefetch job;
        if (!pair[0] && !pair[1]) {
            assert(!job.preparePreview(anchors));
            return;
        }
        assert(pair[0] && pair[1] && job.preparePreview(anchors));
        owner.prepare(pair[0], pair[1]);
        assert(owner.takePrepared(job));
        assert(!owner.takePrepared(job));
    }
    for (const auto* d : pair)
        for (int i = 0; i < HqPrefetch::kParts; ++i) check(owner, *d, i, d->flat);
}

static void dockPreview(PlacePoints& anchors) {
    char pts[] =
        "tb7:toon_landmark_hqDD_SZ_DNARoot/door_1 -18.176 104.147 1.667 -90.00\n"
        "tb7:toon_landmark_hqDD_SZ_DNARoot/door_1_door_origin -18.176 104.147 1.667 -90.00\n"
        "tb7:toon_landmark_hqDD_SZ_DNARoot/door_0 -7.851 104.147 1.667 90.00\n";
    FILE* stream = fmemopen(pts, sizeof(pts) - 1, "r");
    assert(stream);
    anchors.read(stream);
    assert(anchors.count == 3 && !std::fclose(stream));
    HqDoor front = *hqAnchor(anchors.points[2].name);
    HqDoor back = *hqAnchor(anchors.points[0].name);
    char key[] = "hqDD_SZ"; // distinct door and name addresses across translation units
    front.hq = back.hq = key;
    const auto* street = hqAnchor("tb29:toon_landmark_hqDD_DNARoot/door_0");
    HqPrefetch job, owner;
    anchors.count = 2;
    assert(!job.preparePreview(anchors)); // alias cannot fill a missing side
    anchors.count = 3;
    anchors.points[3] = anchors.points[0];
    ++anchors.count;
    assert(!job.preparePreview(anchors)); // ambiguous pair
    --anchors.count;
    const auto saved = anchors.points[2];
    std::strcpy(anchors.points[2].name, "tb29:toon_landmark_hqDD_DNARoot/door_0");
    assert(!job.preparePreview(anchors)); // street and playground cannot share a pair
    anchors.points[2] = saved;
    assert(job.preparePreview(anchors));
    owner.prepare(street, &back);
    owner.pump();
    owner.pump();
    assert(!owner.takePrepared(job));
    check(owner, *street, 0, true);
    check(owner, back, 0, false); // no partial handoff or missed pump
    owner.pump();
    check(owner, back, 0, true);
    owner.prepare(&back, &front);
    assert(!owner.takePrepared(job));
    owner.prepare(&front, &back);
    assert(owner.takePrepared(job));
    owner.prepare(hqAnchor(anchors.points[2].name), hqAnchor(anchors.points[0].name));
    assert(!owner.takePrepared(owner));
    job.prepare(&front, &back);
    for (int i = 0; i < 8; ++i) job.pump(); // last part missing
    assert(!owner.takePrepared(job));
    for (int i = 0; i < HqPrefetch::kParts; ++i) {
        check(owner, front, i, true);
        check(owner, back, i, true);
    }
}

int main(int argc, char** argv) {
    char dir[] = "/tmp/tt-hq.XXXXXX", root[PATH_MAX];
    assert(realpath("romfs", root) && mkdtemp(dir) && !chdir(dir));
    assert(!symlink(root, "romfs:"));
    // Optional pipeline sweep: pass absolute paths to the baked zones/*.pts.
    for (int i = 1; i < argc; ++i) {
        FILE* stream = std::fopen(argv[i], "r");
        assert(stream);
        PlacePoints points;
        points.read(stream);
        assert(!std::ferror(stream) && !std::fclose(stream));
        verifyPreview(points);
    }
    PlacePoints dock;
    dockPreview(dock);
    PlacePoints melody{};
    std::strcpy(melody.points[0].name, "tb4:toon_landmark_hqMM_DNARoot/door_0");
    std::strcpy(melody.points[1].name, "tb4:toon_landmark_hqMM_DNARoot/door_1");
    melody.count = 2;
    verifyPreview(melody); // only side 1 swings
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
    HqPrefetch missing;
    assert(!missing.preparePreview(dock));
    assert(!prep.takePrepared(missing));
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
