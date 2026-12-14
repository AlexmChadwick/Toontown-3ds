// The playground butterflies (DistributedButterfly; docs/design/butterflies.md): models and
// flutter / land tracks from tools/pipeline/bake_butterfly.py, flights replayed from the
// server's setState as DistributedButterfly.enterFlying / enterLanded.
#pragma once

#include <cstdint>

#include "render/anim.h"
#include "render/model.h"
#include "world/asset_loader.h"

namespace tt::net {
class Client;
}
namespace tt::render {
class Renderer;
}

namespace tt::world {

class Butterflies {
public:
    // Toontown Central and Daisy Gardens playgrounds only: queues the six wing sets on the shared
    // AssetLoader (read on the place load frame they froze the card about 700 ms in Old Azahar).
    void setZone(uint32_t zoneId);
    // Every frame: swaps finished reads in and queues the next ones. A wing set draws once its
    // model and both tracks are in.
    void pump();
    void draw(render::Renderer& renderer, const net::Client& client, float eyeX, float eyeY, uint32_t nowMs);
    void shutdown();

private:
    static constexpr int kWings = 6;
    render::Model model_[kWings];
    render::Anim flutter_[kWings], land_[kWings];
    static constexpr int kFiles = kWings * 3; // model, flutter, land per wing set
    static constexpr int kInFlight = 3;       // leave the shared loader's other slots free
    LoadTicket ticket_[kFiles] = {};
    int next_ = kFiles; // next file to queue
    uint64_t queuedMs_ = 0;
    bool loaded_ = false;
};

} // namespace tt::world
