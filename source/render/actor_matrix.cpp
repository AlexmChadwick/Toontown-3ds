#include "render/actor_matrix.h"

namespace tt::render {

// One column at a time keeps the four dot products independent on ARM11.
// The output never aliases either input, so all four left rows can stay
// in VFP registers. Keep citro3d's x,y,z,w accumulation, including zeroes.
void actorProduct(C3D_Mtx& __restrict out, const C3D_Mtx& left, const C3D_Mtx& right) {
    for (int i = 0; i < 4; ++i) {
        const auto dot = [&](const C3D_FVec& row) {
            return row.x * right.r[0].c[i] + row.y * right.r[1].c[i] +
                   row.z * right.r[2].c[i] + row.w * right.r[3].c[i];
        };
        out.r[0].c[i] = dot(left.r[0]);
        out.r[1].c[i] = dot(left.r[1]);
        out.r[2].c[i] = dot(left.r[2]);
        out.r[3].c[i] = dot(left.r[3]);
    }
}

} // namespace tt::render
