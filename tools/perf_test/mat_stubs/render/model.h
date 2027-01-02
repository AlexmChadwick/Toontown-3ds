#pragma once
#include <citro2d.h>
#include <cstdio>
#include <string>
#include <utility>

namespace tt::render {
class Model {
public:
    inline static bool worker = false, failWorker = false, failDirect = false;
    inline static void (*inFlight)() = nullptr;
    inline static unsigned directLoads = 0;
    bool staged = false;
    std::string path;

    bool load(const char* name) {
        assert(!loaded());
        if (worker && inFlight) inFlight();
        if (!worker) ++directLoads;
        if (worker ? failWorker : failDirect) return false;
        staged = worker;
        path = name;
        return true;
    }
    bool loadFrom(FILE*, unsigned, const char*) { assert(false); return false; }
    bool loaded() const { return !path.empty(); }
    C3D_Tex* texture(int i) {
        assert(!i && path == "romfs:/baked/mat_gui.ttm");
        static C3D_Tex tex;
        return &tex;
    }
    void unload() { path.clear(); staged = false; }
    void swap(Model& other) {
        assert(!loaded() && other.loaded());
        path.swap(other.path);
        std::swap(staged, other.staged);
    }
};
} // namespace tt::render
