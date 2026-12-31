#pragma once
#include "render/model.h"
namespace tt::world {
template<int N> struct BasicAssetBatch {
    void pump() {}
    void clear() {}
    void load(render::Model&, const char*) {}
    bool loading() const { return false; }
};
}
