#pragma once

namespace tt::world {

class GagAtlas {
public:
    static GagAtlas& instance();
    bool init();
    void shutdown() {}
    void drawIcon(int track, int level, float x, float y, float size, float depth = 0.55f, float alpha = 1.0f);
};

} // namespace tt::world
