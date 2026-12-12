#pragma once
#include <cmath>
#include <cstring>
#include "world/hq_doors.h"

namespace tt::world {

// Early exterior bakes used the leaf midpoint and reversed both headings.
// Current bakes use door_origin_N. A valid door's local -Y points outdoors.
// Only convert a complete, known pair whose exits point at one another.
template<class Point>
int repairLegacyHq(Point* points, int count) {
    int repaired = 0;
    for (int i = 0; i < count; ++i) {
        Point& a = points[i];
        const char* model = strstr(a.name, ":toon_landmark_hq");
        if (!model) continue;
        model += sizeof(":toon_landmark_") - 1;
        const char* suffix = strstr(model, "_DNARoot/door_0");
        if (!suffix || suffix[sizeof("_DNARoot/door_0") - 1]) continue;
        const HqDoor* hinges[2] = {};
        for (const HqDoor& door : kHqDoors)
            if (strlen(door.hq) == size_t(suffix - model) && !strncmp(door.hq, model, suffix - model))
                hinges[door.n] = &door;
        if (!hinges[0] || !hinges[1]) continue;
        const size_t n = strlen(a.name) - 1;
        Point* b = nullptr;
        for (int j = 0; j < count; ++j)
            if (!strncmp(points[j].name, a.name, n) && !strcmp(points[j].name + n, "1")) {
                b = &points[j];
                break;
            }
        if (!b) continue;
        auto inward = [](const Point& p, const Point& other) {
            const float h = p.h * (3.14159265f / 180);
            const float x = other.x - p.x, y = other.y - p.y;
            return x * sinf(h) - y * cosf(h) > 10.0f && fabsf(x * cosf(h) + y * sinf(h)) < 2.0f;
        };
        if (!inward(a, *b) || !inward(*b, a)) continue;
        for (int k = 0; k < 2; ++k) {
            Point& p = k ? *b : a;
            const HqDoor& door = *hinges[k];
            p.h += 180.0f;
            const float h = p.h * (3.14159265f / 180);
            const float dx = (door.left[0] + door.right[0]) * 0.5f;
            const float dy = (door.left[1] + door.right[1]) * 0.5f;
            p.x -= dx * cosf(h) - dy * sinf(h);
            p.y -= dx * sinf(h) + dy * cosf(h);
            p.z -= (door.left[2] + door.right[2]) * 0.5f;
            for (int j = 0; j < count; ++j) {
                Point& alias = points[j];
                if (strncmp(alias.name, p.name, n + 1) || strcmp(alias.name + n + 1, "_door_origin")) continue;
                alias.x = p.x;
                alias.y = p.y;
                alias.z = p.z;
                alias.h = p.h;
            }
        }
        ++repaired;
    }
    return repaired;
}
} // namespace tt::world
