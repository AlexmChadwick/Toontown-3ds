// Exercise real prop parsing, staging, publication and drawing with the loader
// stepped deterministically, including a cancelled job already in flight.
#include "world/anim_props.h"
#include "render/renderer.h"
#include "world/asset_loader.cpp"
#include <cassert>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>

using namespace tt::world;
using tt::render::Renderer;
namespace fs = std::filesystem;

void tt::crash::installForThisThread() {}
void tt::log::write(const char*, ...) {}

static int models, clips;
static bool failMesh, failClip;
static AnimProps* abandonDuringLoad;

static std::string asset(const char* path, const char* suffix) {
    fs::path name(path);
    assert(name.parent_path() == "sdmc:/3ds/toontown3ds/data/animprops" && name.extension() == suffix);
    return name.stem().string();
}

bool tt::render::Model::load(const char* path) {
    ++models;
    assert(stem.empty());
    if (abandonDuringLoad) {
        abandonDuringLoad->shutdown();
        abandonDuringLoad = nullptr;
    }
    if (failMesh) return false;
    stem = asset(path, ".ttm");
    return true;
}

bool tt::render::Anim::load(const char* path) {
    ++clips;
    assert(stem.empty());
    if (failClip) return false;
    stem = asset(path, ".tta");
    return true;
}

static void hidden(AnimProps& props) {
    Renderer renderer;
    props.draw(renderer, 0, 0, 0);
    assert(renderer.spheres.empty() && renderer.draws.empty());
}

static void visible(AnimProps& props) {
    Renderer renderer;
    props.holdTime(2.625f);
    props.draw(renderer, 0, 0, 999);
    // One off camera and one past the draw distance. Two instances share one mesh.
    assert(renderer.spheres.size() == 4 && renderer.draws.size() == 3);
    const auto& sphere = renderer.spheres.front();
    assert(sphere.centre.x == 14 && sphere.centre.y == 6 && sphere.centre.z == 17 && sphere.centre.w == 1);
    assert(std::fabs(sphere.radius - 12) < 0.001f);
    const auto& d = renderer.draws;
    assert(d[0].stem == "telescope" && d[0].a == 0 && d[0].b == 1 && d[0].blend == 0);
    assert(d[1].stem == "periscope" && d[1].a == 7 && d[1].b == 8 && d[1].blend == .5f);
    assert(d[1].matrix.r[0].y == -3 && d[1].matrix.r[0].w == 20 && d[1].matrix.r[1].w == 4);
    assert(d[2].stem == "fish" && d[2].a == 31 && d[2].b == 32 && d[2].blend == .5f);
    assert(d[2].matrix.r[0].w == 30);
    props.releaseTime();
}

static void checkFree() {
    for (const auto& slot : gSlots) {
        assert(slot.state == SlotState::Free && slot.anim.stem.empty() && slot.model.stem.empty());
    }
}

int main() {
    char dir[] = "/tmp/tt-props.XXXXXX";
    const auto cwd = fs::current_path();
    assert(mkdtemp(dir));
    fs::current_path(dir);
    const fs::path zones("sdmc:/3ds/toontown3ds/data/zones");
    fs::create_directories(zones);
    std::ofstream(zones / "2000.tap")
        << "malformed 0 100\n"
        << "periscope 1 0 -3 0 20 2 0 0 4 0 0 4 5\n"
        << "fish 0 1 0 0 30 0 1 0 0 0 0 1 0\n"
        << "telescope 2 1 0 0 10 0 1 0 0 0 0 1 0\n"
        << "fish 0 1 0 0 -11 0 1 0 0 0 0 1 0\n"
        << "fish 0 1 0 0 999 0 1 0 0 0 0 1 0\n";
    std::ofstream(zones / "2200.tap")
        << "mailbox 0 1 0 0 10 0 1 0 0 0 0 1 0\n"
        << "trash 0 1 0 0 11 0 1 0 0 0 0 1 0\n"
        << "hydrant 0 1 0 0 12 0 1 0 0 0 0 1 0\n"
        << "fish 0 1 0 0 13 0 1 0 0 0 0 1 0\n";
    std::ofstream(zones / "2100.tap")
        << "mismatch 0 1 0 0 5 0 1 0 0 0 0 1 0\n"
        << "hydrant 0 1 0 0 12 0 1 0 0 0 0 1 0\n";

    AnimProps props;
    props.setZone(2000, true); // no worker
    assert(!AssetLoader::available() && models == 3 && clips == 3 && props.finishLoading());
    visible(props);
    props.shutdown();

    AssetLoader::init();
    for (bool fail : {false, true}) {
        models = clips = 0;
        props.setZone(2000, true);
        props.setZone(2000, true);
        assert(AssetLoader::pending() == 6 && !models && !clips);
        for (int i = 0; i < 6; ++i) {
            assert(!props.finishLoading());
            hidden(props);
            failMesh = fail && i == 0;
            failClip = fail && i == 3;
            assert(step());
        }
        failMesh = failClip = false;
        hidden(props);
        assert(props.finishLoading() && props.finishLoading());
        assert(models == 3 + fail && clips == 3 + fail);
        checkFree();
        visible(props);
        props.shutdown();
    }

    // Ready, queued and in-flight jobs from the old zone must all be discarded.
    props.setZone(2000, true);
    assert(step() && step());
    props.setZone(2100, true);
    assert(AssetLoader::pending() == 4);
    while (step()) {}
    assert(props.finishLoading());
    checkFree();
    Renderer next;
    props.draw(next, 0, 0, 0);
    assert(next.spheres.size() == 1 && next.draws.size() == 1 && next.draws[0].stem == "hydrant");
    assert(next.draws[0].matrix.r[0].w == 12 && next.spheres[0].centre.x == 13);
    props.setZone(2000, true);
    abandonDuringLoad = &props;
    assert(step() && !step() && props.finishLoading());
    hidden(props);
    checkFree();

    props.setZone(2000, true);
    assert(step() && !props.finishLoading());
    props.setZone(2000); // interrupted transition forces synchronous completion
    visible(props);
    checkFree();
    props.setZone(9000, true); // missing .tap
    assert(props.finishLoading());
    hidden(props);

    // Even if a future zone has four kinds, only six slots may be used.
    props.setZone(2200, true);
    assert(AssetLoader::pending() == 6);
    while (step()) {}
    assert(props.finishLoading());
    Renderer extra;
    props.draw(extra, 0, 0, 0);
    assert(extra.draws.size() == 4 && extra.draws.back().stem == "fish");
    checkFree();

    // A missing clip also fails its retry. Never publish its orphan mesh.
    props.setZone(2100, true);
    failClip = true;
    while (step()) {}
    assert(props.finishLoading());
    failClip = false;
    hidden(props);
    checkFree();

    // A nearly full pool accepts just one file. The missing clip and other
    // kinds must load synchronously without dropping unrelated requests.
    LoadTicket others[AssetLoader::kSlots - 1];
    for (auto& ticket : others) {
        ticket = AssetLoader::requestModel("busy");
        assert(ticket);
    }
    props.setZone(2000, true);
    assert(AssetLoader::pending() == AssetLoader::kSlots && !props.finishLoading());
    for (auto ticket : others) AssetLoader::cancel(ticket);
    assert(step() && !step() && props.finishLoading());
    visible(props);
    props.shutdown();
    checkFree();
    AssetLoader::shutdown();
    fs::current_path(cwd);
    fs::remove_all(dir);
}
