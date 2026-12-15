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
    // Stagger work under the card. No partial render or repeat attempt
    // when one wing exists and later models are missing.
    wings.setZone(1000);
    models = clips = client.reads = 0;
    tt::render::Renderer renderer;
    wings.setZone(2000, true);
    assert(!models && !clips);
    for (unsigned frame = 1; frame <= 6; ++frame) {
        assert(wings.finishLoading() == (frame == 6));
        assert(models == frame && clips == 2);
        if (frame != 6) {
            wings.draw(renderer, client, 84, -116, 0);
            assert(!client.reads);
        }
    }
    assert(wings.finishLoading(true) && models == 6);
    wings.draw(renderer, client, 84, -116, 0);
    assert(renderer.flights == 1);
    wings.setZone(1000);
    wings.setZone(5000, true);
    assert(!wings.finishLoading());
    wings.setZone(2200);
    assert(wings.finishLoading(true) && models == 7);
    wings.setZone(2000, true);
    assert(!wings.finishLoading());
    wings.setZone(5000);
    assert(wings.finishLoading() && models == 13);
    // Scenery can be ready on any loading frame. The reveal must finish
    // only the remaining wings and expose both clips on the first draw.
    for (unsigned staged = 0; staged < 6; ++staged) {
        wings.setZone(1000);
        models = clips = 0;
        wings.setZone(2000, true);
        for (unsigned i = 0; i < staged; ++i) assert(!wings.finishLoading());
        assert(models == staged);
        assert(wings.finishLoading(true));
        assert(models == 6 && clips == 2);
        tt::render::Renderer first;
        wings.draw(first, client, 84, -116, 0);
        wings.draw(first, client, 84, -116, 5001);
        assert(first.flights == 1 && first.landings == 1);
    }
    installed = false;
    check(12, 12, 0, 0);
}
