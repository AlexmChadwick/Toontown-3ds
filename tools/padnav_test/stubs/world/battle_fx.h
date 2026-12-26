#pragma once
namespace tt::world {
struct GagAtlas {
    static GagAtlas& instance();
    void drawIcon(int track, int level, float x, float y, float size, float depth, float alpha);
};
}
