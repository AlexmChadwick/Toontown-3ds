#pragma once

#include <cstdio>
#include <cstring>

namespace tt::world {

// One pass through the .pts file feeds Place, NPCs and local fishing. Fishing
// has a separate limit: an oversized street can still have spots at the end.
struct PlacePoints {
    static constexpr int kMaxPoints = 256;
    static constexpr int kMaxSpots = 8;
    struct Point {
        char name[64];
        float x, y, z, h;
    };
    struct Spot {
        float x, y, z, h;
    };

    Point points[kMaxPoints];
    Spot spots[kMaxSpots];
    int count = 0;
    int numSpots = 0;

    void clear() { count = numSpots = 0; }

    void read(FILE* file) {
        clear();
        char line[128], name[128];
        while ((count < kMaxPoints || numSpots < kMaxSpots) && std::fgets(line, sizeof(line), file)) {
            // Scan the entire name. A truncated name ending in a digit could
            // otherwise feed its tail to the first float conversion.
            Spot pose;
            if (std::sscanf(line, "%127s %f %f %f %f", name, &pose.x, &pose.y, &pose.z, &pose.h) != 5)
                continue;
            const auto n = std::strlen(name);
            if (count < kMaxPoints && n < sizeof(Point::name)) {
                Point& p = points[count++];
                std::memcpy(p.name, name, n + 1);
                p.x = pose.x;
                p.y = pose.y;
                p.z = pose.z;
                p.h = pose.h;
            }
            // Preserve the fishing reader's 39-character name limit and file
            // order, including duplicate fishing_spot_DNARoot names.
            if (numSpots < kMaxSpots && n <= 39 && !std::strncmp(name, "fishing_spot", 12))
                spots[numSpots++] = pose;
        }
    }

    const Point* find(const char* name) const {
        for (int i = 0; i < count; ++i) {
            if (!std::strcmp(points[i].name, name)) return &points[i];
        }
        return nullptr;
    }

    // Match Place::buildingPoint for a whole street in one pass. Keep
    // the first point at the best rank, independent of file order.
    template<std::size_t N>
    void buildingRoots(const Point* (&roots)[N]) const {
        unsigned char rank[N]{};
        for (auto& root : roots) root = nullptr;
        for (int i = 0; i < count; ++i) {
            const char* p = points[i].name;
            const bool street = p[0] == 't' && p[1] == 'b';
            if (!street && !(p[0] == 's' && p[1] == 'z')) continue;
            p += 2;
            if (*p < '0' || *p > '9' || (*p == '0' && p[1] >= '0' && p[1] <= '9')) continue;
            std::size_t id = 0;
            do {
                id = 10 * id + (*p++ - '0');
            } while (id < N && *p >= '0' && *p <= '9');
            if (id >= N || (*p && (*p != ':' || std::strstr(p + 1, "door")))) continue;
            const unsigned char priority = (street ? 3 : 1) + (*p == 0);
            if (priority > rank[id]) {
                rank[id] = priority;
                roots[id] = &points[i];
            }
        }
    }
};

} // namespace tt::world
