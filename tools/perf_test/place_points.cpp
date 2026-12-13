// Optional arguments are real baked .pts files. Check them against the
// original independent readers before any legacy HQ repair.
#include "world/place_points.h"

#include <cassert>
#include <cstdio>
#include <cstring>

using tt::world::PlacePoints;

static void checkRoots(const PlacePoints& points) {
    const PlacePoints::Point* roots[128];
    points.buildingRoots(roots);
    const char* prefixes[] = {"tb", "sz"};
    for (int block = 0; block < 128; ++block) {
        const PlacePoints::Point* expected = nullptr;
        for (const char* prefix : prefixes) {
            char key[16];
            std::snprintf(key, sizeof(key), "%s%d", prefix, block);
            expected = points.find(key);
            if (expected) break;
            std::strcat(key, ":");
            const auto n = std::strlen(key);
            for (int i = 0; i < points.count; ++i) {
                const auto& point = points.points[i];
                if (!std::strncmp(point.name, key, n) && !std::strstr(point.name + n, "door")) {
                    expected = &point;
                    break;
                }
            }
            if (expected) break;
        }
        assert(expected == roots[block]);
    }
}

template<class A, class B>
static bool samePose(const A& a, const B& b) {
    return a.x == b.x && a.y == b.y && a.z == b.z && a.h == b.h;
}

static void checkFile(FILE* file, PlacePoints& got) {
    std::rewind(file);
    got.read(file);
    std::rewind(file);
    int count = 0, spots = 0;
    char line[128];
    while (std::fgets(line, sizeof(line), file)) {
        char name[128];
        PlacePoints::Spot p;
        if (count < PlacePoints::kMaxPoints &&
            std::sscanf(line, "%127s %f %f %f %f", name, &p.x, &p.y, &p.z, &p.h) == 5 &&
            std::strlen(name) < sizeof(PlacePoints::Point::name)) {
            assert(count < got.count && !std::strcmp(name, got.points[count].name));
            assert(samePose(p, got.points[count]));
            ++count;
        }
        if (spots < PlacePoints::kMaxSpots &&
            std::sscanf(line, "%39s %f %f %f %f", name, &p.x, &p.y, &p.z, &p.h) == 5 &&
            !std::strncmp(name, "fishing_spot", 12)) {
            assert(spots < got.numSpots && samePose(p, got.spots[spots]));
            ++spots;
        }
    }
    assert(count == got.count && spots == got.numSpots);
    checkRoots(got);
    std::fclose(file);
}

int main(int argc, char** argv) {
    PlacePoints got;
    FILE* normal = std::tmpfile();
    assert(normal);
    std::fputs("npc_origin_1 1 2 3 4\n"
               "bad 3 2\n"
               "fishing_spot_DNARoot -5 10 -1 45\n"
               "fishing_spot_DNARoot -8 10 -1 -45\n"
               "fishing_spot_xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx 1 2 3 4\n", normal);
    // A token that exceeds 63 bytes is skipped, even if its tail is numeric.
    std::fprintf(normal, "%063d9 1 2 3 4\n", 1);
    checkFile(normal, got);
    assert(got.count == 4 && got.numSpots == 2);
    assert(got.find("npc_origin_1") && !got.find("npc_origin"));
    assert(got.find("fishing_spot_DNARoot")->x == -5 && got.spots[1].x == -8);

    FILE* blocks = std::tmpfile();
    assert(blocks);
    const char* names[] = {"tb0", "tb01", "sz1:shop", "sz1", "tb1:shop/door_1", "tb1:shop", "tb1:shop2",
                           "sz4", "tb4:shop", "tb4", "tb4", "sz127:end", "tb128", "tb9999999999999999", "tb+8"};
    for (const auto name : names) std::fprintf(blocks, "%s 1 2 3 4\n", name);
    checkFile(blocks, got);

    FILE* extra = std::tmpfile();
    assert(extra);
    for (int i = 0; i < 260; ++i) std::fprintf(extra, "point_%d 1 2 3 4\n", i);
    for (int i = 0; i < 10; ++i) std::fprintf(extra, "fishing_spot_%d %d 2 3 4\n", i, i);
    checkFile(extra, got);
    assert(got.count == 256 && got.numSpots == 8 && got.spots[7].x == 7);
    assert(!got.find("npc_origin_1") && got.find("point_255") && !got.find("point_256"));
    got.clear();
    assert(!got.find("point_255") && !got.numSpots);
    for (int i = 1; i < argc; ++i) {
        FILE* f = std::fopen(argv[i], "r");
        assert(f);
        checkFile(f, got);
    }
    std::printf("Shared place anchors passed, %d baked files checked\n", argc - 1);
}
