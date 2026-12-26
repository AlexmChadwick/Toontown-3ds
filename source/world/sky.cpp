#include "world/sky.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "world/place.h"
#include "world/sky_profile.h"

namespace tt::world {
namespace {

constexpr float kDegToRad = 3.14159265f / 180.0f;

} // namespace

void Sky::preview(u32 zoneId) {
    next_.cancel();
    if (!zoneId || placeKind(zoneId) == PlaceKind::Interior) return;
    const HoodSky* want = skyFor(zoneId);
    // Central's dome and clouds already use the resident travel cache.
    if (!want || !strcmp(want->name, "tt") || (dome_.loaded() && !strcmp(name_, want->name))) return;
    char path[64];
    snprintf(path, sizeof(path), "romfs:/baked/sky/%s.ttm", want->name);
    struct stat st{};
    if (!stat(path, &st) && st.st_size > 0 && st.st_size <= 256 * 1024)
        next_.begin(zoneId, path, size_t(st.st_size));
}

void Sky::setZone(u32 zoneId, bool indoors) {
    const HoodSky* want = indoors ? nullptr : skyFor(zoneId);
    if (want ? dome_.loaded() && !strcmp(name_, want->name) : !dome_.loaded()) return;
    shutdown();
    if (!want) return;
    snprintf(name_, sizeof(name_), "%s", want->name);
    world_ = want->world;
    for (int i = 0; i < 3; i++) horizon_[i] = want->horizon[i] / 255.0f;
    char path[64];
    snprintf(path, sizeof(path), "romfs:/baked/sky/%s.ttm", name_);
    if (!next_.take(zoneId, dome_)) dome_.load(path);
    // bake_sky.py emits separate cloud groups only for TT_sky.
    if (!strcmp(name_, "tt")) {
        cloud1_.load("romfs:/baked/sky/tt_cloud1.ttm");
        cloud2_.load("romfs:/baked/sky/tt_cloud2.ttm");
    }
}

void Sky::draw(render::Renderer& renderer, const C3D_FVec& eye, bool fogged) {
    if (!dome_.loaded()) return;
    // Drawn without depth, so a uniform scale about the eye only changes how far away the sky is,
    // not how it looks: keep every corner inside the far plane (cog_sky reaches 610 units and the
    // Cog HQ boxes over 1,500, past Old 3DS's 520), or the PICA clips them to the clear colour.
    const float ox = world_ ? eye.x : 0.0f, oy = world_ ? eye.y : 0.0f, oz = eye.z;
    const float* lo = dome_.boundsMin();
    const float* hi = dome_.boundsMax();
    float reach = 1.0f;
    for (int i = 0; i < 8; i++) {
        const float x = ((i & 1) ? hi[0] : lo[0]) - ox, y = ((i & 2) ? hi[1] : lo[1]) - oy;
        const float z = ((i & 4) ? hi[2] : lo[2]) - oz;
        reach = fmaxf(reach, sqrtf(x * x + y * y + z * z));
    }
    const float fit = fminf(1.0f, 0.9f * renderer.farPlane() / reach);
    // T(eye) S(fit) T(-eye): seen from the eye the sky looks the same at any far plane (Old 520,
    // New 900). A hood dome sits at (eye.x, eye.y, 0) (CompassEffect PRot | PZ: world Z 0); a Cog
    // HQ box stays where its model put it.
    C3D_Mtx m;
    Mtx_Identity(&m);
    Mtx_Translate(&m, eye.x, eye.y, eye.z, true);
    Mtx_Scale(&m, fit, fit, fit);
    Mtx_Translate(&m, -eye.x, -eye.y, -eye.z, true);
    if (!world_) Mtx_Translate(&m, eye.x, eye.y, 0.0f, true);
    renderer.drawSky(dome_, m, fogged);
    const float h = fmodf(cloudH_, 360.0f) * kDegToRad;
    if (cloud1_.loaded()) {
        C3D_Mtx c = m;
        Mtx_RotateZ(&c, h, true);
        renderer.drawSky(cloud1_, c, fogged);
    }
    if (cloud2_.loaded()) {
        C3D_Mtx c = m;
        Mtx_RotateZ(&c, -0.8f * h, true);
        renderer.drawSky(cloud2_, c, fogged);
    }
}

void Sky::shutdown() {
    dome_.unload();
    cloud1_.unload();
    cloud2_.unload();
    name_[0] = 0;
    horizon_[0] = 0x6A / 255.0f, horizon_[1] = 0xB0 / 255.0f, horizon_[2] = 0xD9 / 255.0f; // no sky: the old clear
}

} // namespace tt::world
