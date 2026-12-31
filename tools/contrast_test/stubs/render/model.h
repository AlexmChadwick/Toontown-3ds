#pragma once

namespace tt::render {
class Model {
public:
    bool loaded() const { return false; }
    bool load(const char*) { return false; }
};
} // namespace tt::render
