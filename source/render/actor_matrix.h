#pragma once
#include <citro3d.h>

namespace tt::render {

// out must be distinct from both inputs. Use Mtx_Multiply for in-place products.
void actorProduct(C3D_Mtx& out, const C3D_Mtx& left, const C3D_Mtx& right);

} // namespace tt::render
