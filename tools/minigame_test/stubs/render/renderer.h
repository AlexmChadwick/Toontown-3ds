#pragma once
#include "render/model.h"
#include <citro3d.h>
namespace tt::render {
struct Renderer {
    int glowDraws = 0;
    float glowY = 0;
    bool drawAdditive(const C3D_Mtx& m, const float (*)[3], const u8 (*)[4], u32, const u16*, u32, bool) {
        ++glowDraws;
        glowY = m.r[1].w;
        return true;
    }
    Model* lastModel = nullptr;
    float modelY = 0;
    void drawModel(Model& model, const C3D_Mtx& m) {
        lastModel = &model;
        modelY = m.r[1].w;
    }
    void drawMorph(Model&, const Anim&, unsigned, unsigned, float, const C3D_Mtx&) {}
    void setUvShift(float, float) {}
    void setBaseTint(float, float, float, float) {}
};
}
