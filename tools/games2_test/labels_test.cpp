// Walk every Photo Fun subject for a whole game and check that its number gets a name tag.
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>

#include "game/photo_subjects.h"
#include "net/dc_generated.h"
#include "world/place.h"

using namespace tt;

static std::set<std::string> tags;

// Renderer and network doubles. Everything else is the production code.
namespace tt::net {
bool Client::sendPhotoScore(uint8_t, const char*, float) { return true; }
bool Client::sendPhotoFilmOut() { return true; }
static NpcToon serverNpc{};
const NpcToon* Client::findNpc(uint32_t doId) const { return doId == serverNpc.doId ? &serverNpc : nullptr; }
} // namespace tt::net
namespace tt::ui {
void Balloons::addSpeaker(float, float, const char* name, const char*, float, float, u32, bool, u8, bool) {
    tags.insert(name);
}
} // namespace tt::ui
namespace tt::render {
Model::~Model() = default;
bool Model::load(const char*) { return true; }
void Model::unload() {}
Anim::~Anim() = default;
void Renderer::drawModel(Model&, const C3D_Mtx&, const Tints*, const C3D_Tex* const*, const BatchBounds*) {}
} // namespace tt::render
namespace tt::world {
void AssetLoader::cancel(unsigned) {}
bool ToonCache::acquire(const ToonDna&, ToonLod, ToonLook*) { return true; }
void ToonCache::release(ToonLook*) {}
void ToonAvatar::play(ToonAnim, float) {}
void ToonAvatar::update(float) {}
void ToonAvatar::draw(render::Renderer&, const C3D_Mtx&, const render::Tints*) const {}
} // namespace tt::world

static C3D_Mtx projection() {
    // Mtx_PerspTilt's layout: clip x = eye y, clip y = -eye x, clip w = distance ahead.
    C3D_Mtx m{};
    m.r[0].y = 1.7f;
    m.r[1].x = -1.0f;
    m.r[2].w = -1.0f;
    m.r[3].z = -1.0f;
    return m;
}

static C3D_Mtx lookAt(const C3D_FVec& eye, float x, float y, float z) {
    float dx = x - eye.x, dy = y - eye.y, dz = z - eye.z;
    const float flat = std::hypot(dx, dy), length = std::hypot(flat, dz);
    dx /= length, dy /= length, dz /= length;
    const float rx = dy * length / flat, ry = -dx * length / flat;
    C3D_Mtx m{};
    auto row = [&](int i, float a, float b, float c) {
        m.r[i] = FVec4_New(a, b, c, -(a * eye.x + b * eye.y + c * eye.z));
    };
    row(0, rx, ry, 0);
    row(1, ry * dz, -rx * dz, rx * dy - ry * dx);
    row(2, -dx, -dy, -dz);
    m.r[3].w = 1;
    return m;
}

static bool tagged(const world::ZoneActors& actors, ui::Balloons& balloons, const C3D_FVec& eye, float x, float y,
                   float z, const char* label) {
    tags.clear();
    actors.addBalloons(balloons, projection(), lookAt(eye, x, y, z + 4));
    for (const auto& tag : tags)
        if (!tag.compare(0, std::strlen(label), label)) return true;
    return false;
}

int main() {
    static world::ToonCache cache;
    alignas(world::Place) static char place[sizeof(world::Place)]; // only its address is kept
    static world::ZoneActors actors;
    static ui::Balloons balloons;
    static net::Client client;
    actors.init(&cache, reinterpret_cast<const world::Place&>(place));
    game::PhotoSubjects subjects;
    constexpr float kStep = 0.25f;
    for (const unsigned hood : {1000u, 2000u, 3000u, 4000u, 5000u, 9000u}) {
        net::Minigame setup{};
        setup.doId = 77;
        setup.numParticipants = 1;
        setup.participants[0] = 42;
        game::PhotoGame photo;
        photo.init(hood, setup, 42);
        const auto* data = photogame::getHoodPhotoData(hood);
        assert(data->hoodId == hood && photo.numSubjects() == data->numPaths);
        C3D_FVec eye{};
        photo.camera(&eye, nullptr);
        float farthest = 0;
        int samples = 0;
        for (; !photo.isDone(); ++samples) {
            subjects.update(&photo, actors);
            assert(actors.npcCount() == data->numPaths);
            for (int i = 0; i < data->numPaths; ++i) {
                float x, y, z, h;
                const char* clip;
                assert(photo.subjectPose(i, &x, &y, &z, &h, &clip));
                farthest = std::fmax(farthest, std::hypot(std::hypot(x - eye.x, y - eye.y), z - eye.z));
                char label[16];
                std::snprintf(label, sizeof(label), "Toon %d  ", i + 1);
                if (tagged(actors, balloons, eye, x, y, z, label)) continue;
                std::printf("hood %u: no tag for %sat %.2f s\n", hood, label, samples * kStep);
                return 1;
            }
            photo.update(client, {}, 0, 0, kStep, 0, false);
        }
        assert(samples * kStep >= data->timeLimit);
        std::printf("hood %u: %d subjects tagged for %d s, farthest %.1f\n", hood, data->numPaths, data->timeLimit,
                    farthest);
        subjects.update(nullptr, actors);
        assert(!actors.npcCount());
    }
    // Ordinary NPCs keep the short range, also in a slot a subject used.
    net::serverNpc.doId = 1;
    net::serverNpc.classId = dc::DistributedNPCBlocker::kClassId; // stands at a fixed position, not an anchor
    std::snprintf(net::serverNpc.name, sizeof(net::serverNpc.name), "Flippy");
    net::Event spawn{};
    spawn.type = net::EventType::NpcSpawn;
    spawn.doId = 1;
    actors.handleEvent(spawn, client);
    float x, y, z, h;
    assert(actors.npcPose(1, &x, &y, &z, &h));
    const uint8_t dna[net::kDnaSize] = {};
    assert(actors.spawnLocalNpc(2, "Tom", dna, x, y, z, h));
    for (const char* name : {"Flippy", "Tom"}) {
        assert(tagged(actors, balloons, FVec4_New(x, y - 59, z + 4, 1), x, y, z, name));
        assert(!tagged(actors, balloons, FVec4_New(x, y - 61, z + 4, 1), x, y, z, name));
    }
    // "Toon N" leaves room for the longest pattern name photo_subjects.cpp passes.
    const char* full = "Toon 2  Aunt Dee Dee Featherkluger-nugget";
    assert(actors.spawnLocalNpc(3, full, dna, 0, 0, 0, 0) && !std::strcmp(actors.npcName(3), full));
    return 0;
}
