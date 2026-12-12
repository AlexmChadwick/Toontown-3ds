#pragma once
#include <citro3d.h>
#include "render/anim.h"
#include "render/model.h"
#include <cassert>
#include <vector>

namespace tt::render {
class Renderer {
public:
    struct Sphere { C3D_FVec centre; float radius; };
    struct Draw { std::string stem; u32 a, b; float blend; C3D_Mtx matrix; };
    std::vector<Sphere> spheres;
    std::vector<Draw> draws;
    bool inView(C3D_FVec centre, float radius) {
        spheres.push_back({centre, radius});
        return centre.x >= 0;
    }
    void drawMorph(const Model& mesh, const Anim& clip, u32 a, u32 b, float blend, const C3D_Mtx& matrix) {
        assert(!mesh.stem.empty() && mesh.stem == clip.stem && mesh.numVertices() == clip.numVertices());
        draws.push_back({mesh.stem, a, b, blend, matrix});
    }
};
}
