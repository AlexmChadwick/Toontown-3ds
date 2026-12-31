#pragma once

namespace tt::world {
struct GagAtlas {
    static GagAtlas& instance() {
        static GagAtlas atlas;
        return atlas;
    }
    void drawIcon(int, int, float, float, float, float, float = 1) {}
};
}
