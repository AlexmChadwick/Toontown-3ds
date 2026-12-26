#pragma once
// The suit atlas keeps a model even when drawHead is recorded on the host.
namespace tt::render {
struct Model {
    bool loaded() const { return true; }
};
}
