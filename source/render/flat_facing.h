#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>

namespace tt::render {

// Qualify actual TTM data, including older SD assets. Only a single-sided
// sheet in local XZ with all triangles facing local -Y can use this path.
template<class Model>
bool isFrontSheet(const Model& model) {
    if (!model.loaded() || !model.absoluteIndices() || !model.numBatches() ||
        model.posOffset()[1] != 0 || !(model.posScale()[0] > 0 && model.posScale()[2] > 0)) return false;
    for (unsigned i = 0; i < model.numBatches(); ++i) {
        const auto& b = model.batch(i);
        const unsigned count = model.numTriangles() * 3;
        if ((b.flags & 1) || !b.numIndices || b.numIndices % 3 ||
            b.firstIndex > count || b.numIndices > count - b.firstIndex) return false;
        for (unsigned j = 0; j < b.numIndices; j += 3) {
            int16_t q[3][3];
            for (unsigned k = 0; k < 3; ++k) {
                const unsigned v = model.indices()[b.firstIndex + j + k];
                if (v >= model.numVertices()) return false;
                memcpy(q[k], static_cast<const uint8_t*>(model.vertices()) + 16 * v, sizeof(q[k]));
                if (q[k][1]) return false;
            }
            // Signed differences can span the full 16-bit range.
            const int64_t dx = q[1][0] - q[0][0], dz = q[1][2] - q[0][2];
            if (dx * (q[2][2] - q[0][2]) <= dz * (q[2][0] - q[0][0])) return false;
        }
    }
    return true;
}

struct FlatFacing {
    float x, y, z, cutoff;

    // Cross the placed X and Z axes, including any reflection. The door
    // translates along X and normalizes the axes, preserving this plane.
    // Leave two world units around edge-on faces for stereo and rounding.
    static FlatFacing fromRows(const float* rows) {
        const float x = rows[1]*rows[8] - rows[2]*rows[7];
        const float y = rows[2]*rows[6] - rows[0]*rows[8];
        const float z = rows[0]*rows[7] - rows[1]*rows[6];
        const float len = std::sqrt(x*x + y*y + z*z);
        if (!(len > 0.001f)) return {};
        return {x, y, z, x*rows[9] + y*rows[10] + z*rows[11] - 2.0f*len};
    }

    bool behind(float ex, float ey, float ez) const { return x*ex + y*ey + z*ez < cutoff; }
};

} // namespace tt::render
