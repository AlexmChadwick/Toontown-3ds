#pragma once

namespace tt::game {

enum class ZonePhase : unsigned char { Idle, PrepareCard, Cover, Streaming };

struct ZoneCard {
    ZonePhase phase = ZonePhase::Idle;
    bool releasePending = false;

    template<class Input>
    void filterInput(Input& in) const {
        if (phase == ZonePhase::Idle) return;
        in.held = in.down = 0;
        in.pad.dx = in.pad.dy = 0;
        in.cstick.dx = in.cstick.dy = 0;
    }

    template<class Cleanup>
    void abort(Cleanup cleanup) {
        if (phase == ZonePhase::Idle && !releasePending) return;
        cleanup();
        releasePending = false;
        phase = ZonePhase::Idle;
    }

    template<class Client, class Cleanup>
    bool returnToFrontEnd(const Client& net, Cleanup cleanup) {
        if (!net.fatal() && !net.avatarListReady()) return false;
        abort(cleanup);
        return true;
    }
};

} // namespace tt::game
