#pragma once
namespace tt::render {
struct Model {
    bool load(const char*) { return true; }
    void unload() {}
    void swap(Model&) {}
};
}
