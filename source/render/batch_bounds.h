#pragma once

namespace tt::render {

// Zone vertices are baked in world space. Only valid for an identity draw.
struct BatchBounds {
    float lo[3], hi[3];
};

} // namespace tt::render
