// Preflight the arena before the loader allocates linear memory. Model
// geometry shares its pool with two clip sets. Mip chains use a separate pool.
#pragma once

#include <cstdint>

namespace tt::render { class Model; }

namespace tt::world {

constexpr uint32_t kVpClipLimit = 2800000;
constexpr uint32_t kCfoClipLimit = 2004480;
constexpr uint32_t kCjClipLimit = 1700000;
constexpr uint32_t kCeoClipLimit = 1600000;
constexpr uint32_t kCfoGoonReserve = 1536 * 1024;

class BossBudget {
public:
    explicit BossBudget(uint32_t clipLimit, uint32_t reserve = 0)
        : geometry_(2ull * clipLimit + reserve) {}

    // A rejected file does not change the balance. All four bosses can
    // omit optional lobby doors while retaining the admitted arena.
    bool addModel(const char* path, uint16_t maxDimension = 128);
    bool doorsFit(const char* left, const char* right) const {
        BossBudget withDoors = *this;
        return withDoors.addModel(left, 256) && withDoors.addModel(right, 256);
    }
    uint64_t geometry() const { return geometry_; }
    uint64_t textures() const { return textures_; }

private:
    uint64_t geometry_;
    uint64_t textures_ = 0;
};

bool bossClipFits(const char* directory, const char* const* names, const char* clip,
                  const render::Model* models, uint32_t limit);
enum class BossPart { Joint, Mesh, Goon };
bool bossClipPartFits(const char* path, uint32_t vertices, BossPart kind, uint32_t& remaining);

} // namespace tt::world
