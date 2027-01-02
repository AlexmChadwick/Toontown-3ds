#include "net/device_pairing.h"

#include <cassert>
#include <cstdio>
#include <string>
#include <type_traits>

using Flow = tt::net::DevicePairing;
using State = Flow::State;
using View = std::string_view;
static_assert(sizeof(Flow) <= 104);
static_assert(!std::is_copy_constructible_v<Flow> && !std::is_move_constructible_v<Flow>);

namespace {
const std::string kDevice(43, 'D');
const std::string kTicket(43, 'T');
constexpr View kCode = "0A1345E78F";

struct TestLink final : tt::net::PairingLink {
    bool account = true, game = true, send = true;
    unsigned starts = 0, polls = 0, attempts = 0, aborts = 0;
    uint64_t id = 0;
    bool accountVerified() const override { return account; }
    bool gameVerified() const override { return game; }
    bool start(uint64_t n) override {
        ++starts;
        id = n;
        return send;
    }
    bool redeem(uint64_t n, View device) override {
        assert(device == kDevice);
        ++polls;
        id = n;
        return send;
    }
    bool handoff(View ticket) override {
        assert(ticket == kTicket);
        ++attempts;
        return send;
    }
    void abortRequest(uint64_t request) override {
        assert(request == id);
        ++aborts;
    }
};

void clean(const Flow& flow, State expected) {
    assert(flow.state() == expected && !flow.code()[0] && !flow.secondsLeft());
    const auto bytes = View(reinterpret_cast<const char*>(&flow), sizeof(flow));
    assert(bytes.find(kDevice) == View::npos && bytes.find(kCode) == View::npos &&
           bytes.find(kTicket) == View::npos);
}

void waiting(TestLink& link, Flow& flow, unsigned expires = 300) {
    assert(flow.begin(0));
    assert(!flow.begin(1));
    flow.offer(link.id, 200, kCode, kDevice, expires);
    assert(flow.code() == kCode && flow.secondsLeft() == expires);
    flow.update(5199);
    assert(flow.state() == State::Waiting);
    flow.update(5200);
    assert(flow.state() == State::Polling);
}

void once() {
    TestLink link;
    Flow flow(link);
    waiting(link, flow);
    const auto first = link.id;
    flow.update(5201);
    assert(link.polls == 1);
    flow.pending(first, 5400);
    flow.update(10399);
    assert(flow.secondsLeft() == 290 && link.polls == 1);
    flow.update(10400);
    flow.approved(first, 10405, kTicket);
    flow.failed(first);
    assert(!link.attempts && link.polls == 2);
    flow.approved(link.id, 10410, kTicket);
    flow.approved(link.id, 10412, kTicket);
    flow.cancel();
    flow.update(11000);
    clean(flow, State::HandedOff);
    assert(link.attempts == 1 && !link.aborts);
}

void cancellation() {
    TestLink link;
    {
        Flow flow(link);
        assert(flow.begin(0));
        const auto first = link.id;
        flow.cancel();
        clean(flow, State::Cancelled);
        assert(flow.begin(100));
        flow.offer(first, 110, kCode, kDevice, 300);
        assert(!flow.code()[0] && flow.state() == State::Starting);
        flow.cancel();
        waiting(link, flow);
        const auto old = link.id;
        flow.cancel();
        clean(flow, State::Cancelled);
        waiting(link, flow);
        flow.approved(old, 5300, kTicket);
        assert(flow.state() == State::Polling);
    }
    assert(link.aborts == 4 && !link.attempts);
}

void deadlines() {
    TestLink link;
    Flow flow(link);
    assert(flow.begin(0));
    flow.offer(link.id, 1000, kCode, kDevice, 1);
    clean(flow, State::Expired);
    waiting(link, flow, 6);
    flow.approved(link.id, 6000, kTicket);
    clean(flow, State::Expired);
    waiting(link, flow);
    flow.approved(link.id, 35200, kTicket);
    clean(flow, State::Expired);
    waiting(link, flow);
    flow.approved(link.id, 5199, kTicket);
    clean(flow, State::Failed);
    waiting(link, flow);
    flow.pending(link.id, 5300);
    flow.update(299999);
    assert(flow.secondsLeft() == 1);
    flow.pending(link.id, 300000);
    clean(flow, State::Expired);
    assert(!link.attempts);
}

void errors() {
    for (bool account : {true, false}) {
        TestLink link;
        Flow flow(link);
        bool& channel = account ? link.account : link.game;
        channel = false;
        assert(!flow.begin(0) && !link.starts);
        clean(flow, State::Failed);
        channel = true;
        waiting(link, flow);
        channel = false;
        flow.approved(link.id, 5201, kTicket);
        clean(flow, State::Failed);
        assert(!link.attempts);
    }

    TestLink link;
    Flow flow(link);
    const auto invalid = [&](View code, View device, unsigned seconds) {
        assert(flow.begin(0));
        flow.offer(link.id, 200, code, device, seconds);
        clean(flow, State::Failed);
    };
    invalid(kCode, kDevice, 0);
    invalid(kCode, kDevice, 301);
    invalid(kCode.substr(1), kDevice, 300);
    invalid("abcdefghij", kDevice, 300);
    invalid(kCode, kDevice.substr(1), 300);
    invalid(kCode, std::string(43, '\0'), 300);
    assert(flow.begin(0));
    flow.failed(link.id);
    clean(flow, State::Failed);
    waiting(link, flow);
    flow.approved(link.id, 5201, std::string(43, '='));
    clean(flow, State::Failed);
    assert(!link.attempts);
    waiting(link, flow);
    link.send = false;
    flow.approved(link.id, 5201, kTicket);
    clean(flow, State::Failed);
    assert(link.attempts == 1);
    assert(!flow.begin(0));
    clean(flow, State::Failed);
    link.send = true;
    assert(flow.begin(0));
    flow.offer(link.id, 200, kCode, kDevice, 300);
    link.send = false;
    flow.update(5200);
    clean(flow, State::Failed);
}
} // namespace

int main() {
    once();
    cancellation();
    deadlines();
    errors();
    std::printf("Pairing state, privacy and timing checks passed (%zu bytes)\n", sizeof(Flow));
}
