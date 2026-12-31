#pragma once
namespace tt::render {
struct Model {
    bool loaded() const { return false; }
    void unload() {}
};
}
