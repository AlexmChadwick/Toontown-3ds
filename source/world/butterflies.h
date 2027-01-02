// The playground butterflies (DistributedButterfly; docs/design/butterflies.md): models and
// flutter / land tracks from tools/pipeline/bake_butterfly.py, flights replayed from the
// server's setState as DistributedButterfly.enterFlying / enterLanded.
#pragma once

#include <cstdint>

#include "render/anim.h"
#include "render/model.h"

namespace tt::net {
class Client;
}
namespace tt::render {
class Renderer;
}

namespace tt::world {

class Butterflies {
public:
    // Loads the six wing sets in Toontown Central and Daisy Gardens playgrounds only.
    void setZone(uint32_t zoneId, bool stream = false);
    // During Old 60 travel, upload a wing set per card frame.
    bool finishLoading(bool force = false);
    void draw(render::Renderer& renderer, const net::Client& client, float eyeX, float eyeY, uint32_t nowMs);
    void shutdown();

private:
    static constexpr int kWings = 6;
    render::Model model_[kWings];
    render::Anim flutter_[kWings], land_[kWings];
    // Attempt state is independent of success so an incomplete SD bake is tried only once.
    bool attempted_ = false;
    uint8_t nextWing_ = kWings;
    uint8_t flutterMask_ = 0, landMask_ = 0;
    static_assert(kWings <= 8);
};

} // namespace tt::world
