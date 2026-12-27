#include "world/boss_budget.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "render/anim.h"
#include "render/model.h"
#include "world/zone.h"

namespace tt::world {
namespace {

bool validTransform(const float scale[3], const float offset[3]) {
    for (int i = 0; i < 3; ++i)
        if (!std::isfinite(scale[i]) || scale[i] <= 0 || !std::isfinite(offset[i])) return false;
    return true;
}

// Match ttm.py level_size, including every mip that C3D_TexInitWithParams
// will allocate. A small declared payload cannot stand in for a large texture.
bool validTexture(const render::TexEntry& tex, uint16_t maxDimension) {
    constexpr uint8_t kBits[] = {32, 0, 16, 16, 16, 16, 0, 8, 8, 8, 0, 0, 4, 8};
    uint32_t w = tex.width, h = tex.height;
    if (tex.format >= sizeof(kBits) || !kBits[tex.format] || !tex.mipLevels ||
        w > maxDimension || h > maxDimension || (w & (w - 1)) || (h & (h - 1))) return false;
    uint32_t bytes = 0;
    for (int i = 0; i < tex.mipLevels; ++i, w >>= 1, h >>= 1) {
        if (w < 8 || h < 8) return false;
        bytes += w * h * kBits[tex.format] / 8;
    }
    return bytes == tex.dataSize;
}

} // namespace

bool BossBudget::addModel(const char* path, uint16_t maxDimension) {
    FILE* file = std::fopen(path, "rb");
    if (!file) return false;
    render::ModelHeader h{};
    const bool read = std::fread(&h, sizeof(h), 1, file) == 1;
    const long size = std::fseek(file, 0, SEEK_END) == 0 ? std::ftell(file) : -1;
    const uint64_t vertices = uint64_t(h.numVertices) * 16;
    const uint64_t indices = uint64_t(h.numIndices) * 2;
    bool valid = read && size >= long(sizeof(h)) && !std::memcmp(h.magic, "TTM1", 4) && h.version == 1 &&
                 h.numTextures <= 64 && h.numBatches && h.numBatches <= 150 && h.numVertices &&
                 h.numVertices <= 65535 && h.numIndices && h.numIndices % 3 == 0 &&
                 validTransform(h.posScale, h.posOffset) && h.texTableOffset >= sizeof(h) &&
                 uint64_t(h.texTableOffset) + h.numTextures * sizeof(render::TexEntry) <= h.batchTableOffset &&
                 uint64_t(h.batchTableOffset) + h.numBatches * sizeof(render::Batch) <= h.vertexOffset &&
                 h.vertexOffset + vertices <= h.indexOffset && h.indexOffset + indices <= uint64_t(size) &&
                 geometry_ + vertices + indices <= Zone::kGeometryBudget &&
                 std::fseek(file, h.texTableOffset, SEEK_SET) == 0;
    uint64_t textures = textures_;
    for (int i = 0; valid && i < h.numTextures; ++i) {
        render::TexEntry tex{};
        valid = std::fread(&tex, sizeof(tex), 1, file) == 1 && validTexture(tex, maxDimension) &&
                tex.dataOffset >= h.indexOffset + indices && uint64_t(tex.dataOffset) + tex.dataSize <= uint64_t(size);
        textures += tex.dataSize;
    }
    std::fclose(file);
    if (!valid || textures > Zone::kTextureBudget) return false;
    geometry_ += vertices + indices;
    textures_ = textures;
    return true;
}

bool bossClipPartFits(const char* path, uint32_t vertices, BossPart kind, uint32_t& remaining) {
    FILE* file = std::fopen(path, "rb");
    if (!file) return false;
    render::AnimHeader h{};
    const bool read = std::fread(&h, sizeof(h), 1, file) == 1;
    const long size = std::fseek(file, 0, SEEK_END) == 0 ? std::ftell(file) : -1;
    std::fclose(file);
    const uint64_t bytes = uint64_t(h.numFrames) * h.frameStride;
    const uint64_t end = h.framesOffset + bytes;
    if (!read || size < long(sizeof(h)) || std::memcmp(h.magic, "TTA1", 4) || h.version != 1 ||
        h.flags > 1 || h.reserved0 || !vertices || vertices > 4096 || h.numVertices != vertices ||
        !h.numFrames || h.numFrames > (kind == BossPart::Goon ? 120 : 72) ||
        !std::isfinite(h.fps) || h.fps <= 0 || h.fps > 24 ||
        !validTransform(h.posScale, h.posOffset) || h.frameStride != vertices * 8 ||
        h.framesOffset < sizeof(h) || end > uint64_t(size) || bytes > remaining ||
        (kind == BossPart::Joint && !h.flags) || (kind == BossPart::Goon && h.flags) ||
        (h.flags && (h.attachOffset < end || uint64_t(h.attachOffset) + h.numFrames * 48 > uint64_t(size))))
        return false;
    remaining -= uint32_t(bytes);
    return true;
}

bool bossClipFits(const char* directory, const char* const* names, const char* clip,
                  const render::Model* models, uint32_t limit) {
    for (int part = 0; part < 4; ++part) {
        char path[160];
        std::snprintf(path, sizeof(path), "%s%s_%s.tta", directory, names[part], clip);
        const auto kind = part < 2 ? BossPart::Joint : BossPart::Mesh;
        if (!bossClipPartFits(path, models[part].numVertices(), kind, limit)) return false;
    }
    return true;
}

} // namespace tt::world
