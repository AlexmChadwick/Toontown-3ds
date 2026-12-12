#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include "world/hq_doors.h"

namespace tt::world {

// The original TTC near mesh and the bundled fallback baked both black
// doorFrameHole panels into one opaque draw in front of the closed doors.
// Match the two diagonal door planes and the complete 21-triangle mask.
// The opening movie draws its own holes, separately from the static mesh.
inline constexpr auto legacyTtcDoorMask = [](const auto& model, const auto& batch) {
    if (batch.texture != 0xffff || batch.blend || batch.flags || batch.tint || batch.texSlot ||
        batch.layer != 1 || batch.numIndices != 63 || (batch.numVertices != 29 && batch.numVertices != 63))
        return false;
    if (batch.firstVertex > model.numVertices() || batch.numVertices > model.numVertices() - batch.firstVertex)
        return false;
    const auto* vertices = static_cast<const uint8_t*>(model.vertices());
    const auto* scale = model.posScale();
    const auto* offset = model.posOffset();
    unsigned sides = 0;
    for (uint32_t i = 0; i < batch.numVertices; ++i) {
        const auto* v = vertices + 16 * (batch.firstVertex + i);
        if (v[12] || v[13] || v[14] || v[15] != 255) return false;
        int16_t q[3];
        memcpy(q, v, sizeof(q));
        const float x = q[0] * scale[0] + offset[0];
        const float y = q[1] * scale[1] + offset[1];
        const float z = q[2] * scale[2] + offset[2];
        if (fabsf(x - y) > 6.4f || z < 3.97f || z > 10.18f) return false;
        if (fabsf(x + y - 49.46f) < 0.015f) sides |= 1;
        else if (fabsf(x + y - 75.0f) < 0.015f) sides |= 2;
        else return false;
    }
    return sides == 3;
};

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
