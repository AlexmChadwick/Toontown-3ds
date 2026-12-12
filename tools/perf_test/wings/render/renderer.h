#pragma once
#include <cstdint>
using u32 = uint32_t;
struct C3D_Mtx {};
inline void Mtx_Identity(C3D_Mtx*) {}
inline void Mtx_Translate(C3D_Mtx*, float, float, float, bool) {}
inline void Mtx_RotateZ(C3D_Mtx*, float, bool) {}
namespace tt::render {
struct Tints {
    float rgba[2][4];
    void setAll(float, float, float) {}
};
class Renderer {
public:
    unsigned flights = 0, landings = 0;
    void drawMorph(Model&, const Anim& a, u32, u32, float, C3D_Mtx&, Tints*) {
        ++(a.flutter ? flights : landings);
    }
};
}
