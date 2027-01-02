#include "game/zone_card.h"
#include <cassert>
#include <initializer_list>

struct Client {
    bool ejected, roster;
    bool fatal() const { return ejected; }
    bool avatarListReady() const { return roster; }
};

struct Input {
    unsigned held, down;
    struct Stick { int dx, dy; } pad{}, cstick{};
};

int main() {
    using namespace tt::game;
    constexpr unsigned a = 1, touch = 1 << 20;
    for (auto phase : {ZonePhase::PrepareCard, ZonePhase::Cover, ZonePhase::Streaming, ZonePhase::Idle}) {
        for (Client net : {Client{true, false}, Client{false, true}}) {
            ZoneCard card{phase, phase == ZonePhase::Idle}; // Idle can still owe a release after reveal.
            int releases = 0;
            auto cleanup = [&] { ++releases; };
            assert(!card.returnToFrontEnd(Client{}, cleanup));
            assert(!releases && card.phase == phase);
            Input blocked{a, touch};
            card.filterInput(blocked);
            if (phase != ZonePhase::Idle) assert(!blocked.held && !blocked.down);
            assert(card.returnToFrontEnd(net, cleanup));
            assert(card.phase == ZonePhase::Idle && !card.releasePending && releases == 1);
            for (unsigned key : {a, touch}) {
                Input next{key, key};
                card.filterInput(next);
                assert(next.down == key && next.held == key);
            }
            card.abort(cleanup);
            assert(releases == 1);
        }
    }
}
