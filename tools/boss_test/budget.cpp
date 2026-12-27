// Exercise the runtime checks with short, oversized and real arena files.
#include "world/boss_budget.h"
#include "world/zone.h"
#include "render/anim.h"
#include "render/model.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>

namespace fs = std::filesystem;
using namespace tt::world;
using namespace tt::render;

namespace {
constexpr const char* kPath = "sdmc-out/boss-test/budget.bin";

void writeFile(const void* header, const TexEntry* texture, long size) {
    FILE* f = std::fopen(kPath, "wb");
    assert(f && std::fwrite(header, 64, 1, f) == 1);
    if (texture) assert(std::fwrite(texture, sizeof(*texture), 1, f) == 1);
    assert(std::fseek(f, size - 1, SEEK_SET) == 0 && std::fputc(0, f) == 0);
    assert(std::fclose(f) == 0);
}

void testModels() {
    ModelHeader h{{'T','T','M','1'}, 1, 0, 1, 1, 1, 3, {1, 1, 1}, {}, 64, 112, 136, 152, 0};
    TexEntry t{128, 128, 0, 1, 0, 0, 158, 65536, {}};
    const long size = t.dataOffset + t.dataSize;
    writeFile(&h, &t, size);

    // Geometry costs 16 + 3 * 2 bytes, independent of the RGBA8 payload.
    BossBudget exact((Zone::kGeometryBudget - 22) / 2);
    assert(exact.addModel(kPath) && exact.geometry() == Zone::kGeometryBudget);
    assert(exact.textures() == t.dataSize && !exact.addModel(kPath));
    assert(!BossBudget(0, Zone::kGeometryBudget - 21).addModel(kPath));
    assert(!BossBudget(UINT32_MAX, 2).addModel(kPath));
    BossBudget textures(kCfoClipLimit, kCfoGoonReserve);
    for (unsigned i = 0; i < Zone::kTextureBudget / t.dataSize; ++i) assert(textures.addModel(kPath));
    const auto before = textures.geometry();
    assert(!textures.addModel(kPath));
    assert(textures.geometry() == before && textures.textures() == Zone::kTextureBudget);

    BossBudget arena(kVpClipLimit);
    writeFile(&h, &t, size - 1);
    assert(!arena.addModel(kPath));
    t.mipLevels = 2;
    writeFile(&h, &t, size);
    assert(!arena.addModel(kPath)); // missing second mip
    t.mipLevels = 1;
    t.dataOffset = UINT32_MAX;
    writeFile(&h, &t, size);
    assert(!arena.addModel(kPath));
    t.dataOffset = 158;
    h.vertexOffset = h.indexOffset;
    writeFile(&h, &t, size);
    assert(!arena.addModel(kPath));
    h.vertexOffset = 136;
    h.numIndices = UINT32_MAX;
    writeFile(&h, &t, size);
    assert(!arena.addModel(kPath));
    assert(arena.geometry() == 2 * kVpClipLimit && arena.textures() == 0);

    // 256 is allowed for an optional elevator door, never a regular part.
    h.numIndices = 3;
    t.width = 256;
    t.dataSize *= 2;
    writeFile(&h, &t, t.dataOffset + t.dataSize);
    assert(!arena.addModel(kPath) && arena.doorsFit(kPath, kPath));
    BossBudget oneDoor(0, Zone::kGeometryBudget - 22);
    assert(!oneDoor.doorsFit(kPath, kPath) && oneDoor.textures() == 0);
    assert(oneDoor.addModel(kPath, 256));
}

void testClips() {
    AnimHeader h{{'T','T','A','1'}, 1, 1, 1, 2, 0, 12, {1, 1, 1}, {}, 64, 8, 80, {}};
    uint32_t left = 31;
    writeFile(&h, nullptr, 176);
    assert(!bossClipPartFits(kPath, 2, BossPart::Joint, left));
    assert(!bossClipPartFits(kPath, 1, BossPart::Goon, left));
    assert(bossClipPartFits(kPath, 1, BossPart::Joint, left) && left == 15);
    assert(!bossClipPartFits(kPath, 1, BossPart::Mesh, left) && left == 15);
    left = 16;
    writeFile(&h, nullptr, 175);
    assert(!bossClipPartFits(kPath, 1, BossPart::Joint, left));
    h.attachOffset = 79;
    writeFile(&h, nullptr, 176);
    assert(!bossClipPartFits(kPath, 1, BossPart::Joint, left));
    h.flags = 0;
    h.attachOffset = 0;
    writeFile(&h, nullptr, 80);
    assert(!bossClipPartFits(kPath, 1, BossPart::Joint, left));
    assert(bossClipPartFits(kPath, 1, BossPart::Mesh, left) && left == 0);
    left = kCfoGoonReserve;
    h.numFrames = 120;
    writeFile(&h, nullptr, 1024);
    assert(!bossClipPartFits(kPath, 1, BossPart::Mesh, left));
    assert(bossClipPartFits(kPath, 1, BossPart::Goon, left));
    h.frameStride = UINT32_MAX;
    writeFile(&h, nullptr, 1024);
    assert(!bossClipPartFits(kPath, 1, BossPart::Goon, left));
    h.frameStride = 8;
    h.fps = NAN;
    writeFile(&h, nullptr, 1024);
    assert(!bossClipPartFits(kPath, 1, BossPart::Goon, left));
    assert(std::remove(kPath) == 0);
    assert(!BossBudget(0).addModel(kPath) && !bossClipPartFits(kPath, 1, BossPart::Goon, left));
}

uint32_t vertices(const fs::path& path) {
    FILE* f = std::fopen(path.c_str(), "rb");
    ModelHeader h{};
    assert(f && std::fread(&h, sizeof(h), 1, f) == 1);
    std::fclose(f);
    return h.numVertices;
}

void testBake(const fs::path& data, const std::string& prefix, uint32_t limit) {
    const auto dir = data / "boss";
    if (!fs::exists(dir / (prefix + "_arena.ttm"))) return;
    BossBudget budget(limit, prefix == "cfo" ? kCfoGoonReserve : 0);
    int clips = 0;
    for (const auto& entry : fs::directory_iterator(dir)) {
        const auto& path = entry.path();
        const std::string file = path.filename().string();
        if (file.find(prefix + "_") != 0) continue;
        if (path.extension() == ".ttm") assert(budget.addModel(path.c_str()));
        if (file.find(prefix + "_legs_") != 0 || path.extension() != ".tta") continue;
        uint32_t remaining = limit;
        const auto suffix = file.substr((prefix + "_legs").size());
        for (const std::string part : {"legs", "torso", "head", "treads"}) {
            const auto base = prefix + "_" + part;
            const auto kind = part == "legs" || part == "torso" ? BossPart::Joint : BossPart::Mesh;
            assert(bossClipPartFits((dir / (base + suffix)).c_str(), vertices(dir / (base + ".ttm")), kind, remaining));
        }
        ++clips;
    }
    assert(clips == 24);
    const auto props = data / "level/props";
    if (prefix == "cfo" && fs::exists(props / "goon_pg_full.ttm")) {
        const auto model = props / "goon_pg_full.ttm";
        assert(budget.addModel(model.c_str()) && budget.addModel((props / "goon_cone.ttm").c_str()));
        uint32_t remaining = kCfoGoonReserve;
        for (const std::string clip : {"walk", "collapse", "recovery"}) {
            const auto path = props / ("goon_pg_full_" + clip + ".tta");
            assert(bossClipPartFits(path.c_str(), vertices(model), BossPart::Goon, remaining));
        }
    }
    const auto type = prefix == "ceo" ? "bb" : prefix;
    const auto left = data / "cogbldg" / ("hqelev_" + type + "_left.ttm");
    const auto right = data / "cogbldg" / ("hqelev_" + type + "_right.ttm");
    if (fs::exists(left) && fs::exists(right)) {
        assert(budget.doorsFit(left.c_str(), right.c_str()));
        assert(budget.addModel(left.c_str(), 256) && budget.addModel(right.c_str(), 256));
    }
    std::printf("%s: %d clip sets, %llu geometry reserved, %llu texture bytes\n", prefix.c_str(), clips,
                static_cast<unsigned long long>(budget.geometry()), static_cast<unsigned long long>(budget.textures()));
}
} // namespace

int main(int argc, char** argv) {
    testModels();
    testClips();
    if (argc == 2) {
        testBake(argv[1], "vp", kVpClipLimit);
        testBake(argv[1], "cfo", kCfoClipLimit);
        testBake(argv[1], "cj", kCjClipLimit);
        testBake(argv[1], "ceo", kCeoClipLimit);
    }
    std::puts("Boss arena budget checks passed");
}
