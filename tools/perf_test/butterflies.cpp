// Exercise the real loader and draw decisions with counted host stand-ins.
#include <cassert>
#include <initializer_list>
#include "core/log.h"
#include <cstring>
#include "world/butterflies.h"
#include "net/client.h"
#include "render/renderer.h"

void tt::log::write(const char*, ...) {}

static unsigned models, clips, flutterVertices, landVertices;
static bool installed;
bool tt::render::Model::load(const char* path) {
    ++models;
    return installed && std::strstr(path, "wing_0.ttm");
}
bool tt::render::Anim::load(const char* path) {
    ++clips;
    assert(std::strstr(path, "wing_0_"));
    flutter = std::strstr(path, "_flutter.tta");
    vertices = flutter ? flutterVertices : landVertices;
    return loaded();
}

int main() {
    tt::world::Butterflies wings;
    tt::net::Client client;
    client.slots[0].active = true;
    client.slots[1].active = true;
    client.slots[1].doId = 7; // unavailable wing next to the available one
    auto check = [&](unsigned flutter, unsigned land, unsigned expectedFlights, unsigned expectedLandings) {
        wings.setZone(1000);
        models = clips = client.reads = 0;
        flutterVertices = flutter;
        landVertices = land;
        wings.setZone(2000);
        wings.setZone(5000);
        tt::render::Renderer renderer;
        for (unsigned t : {0u, 5000u, 5001u}) wings.draw(renderer, client, 84, -116, t);
        assert(models == 6 && clips == (installed ? 2 : 0));
        assert(renderer.flights == expectedFlights && renderer.landings == expectedLandings);
        if (!expectedFlights && !expectedLandings) assert(client.reads == 0);
    };
    check(12, 12, 0, 0);
    installed = true;
    check(12, 0, 2, 0);
    check(0, 12, 0, 1);
    check(7, 12, 0, 1);
    check(7, 7, 0, 0);
    check(12, 12, 2, 1);
    installed = false;
    check(12, 12, 0, 0);
}
