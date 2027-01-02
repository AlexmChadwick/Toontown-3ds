// Private binary channel to the host fixture only. Never emit grants to stdout or stderr.
#include "net/device_pairing.h"

#include <sys/stat.h>
#include <unistd.h>

namespace {
constexpr int kPipe = 3;
using View = std::string_view;

bool send(View data) {
    while (!data.empty()) {
        const auto n = write(kPipe, data.data(), data.size());
        if (n <= 0) return false;
        data.remove_prefix(static_cast<size_t>(n));
    }
    return true;
}

template<size_t N>
bool readField(char (&data)[N]) {
    for (size_t pos = 0; pos < N;) {
        const auto n = read(kPipe, data + pos, N - pos);
        if (n <= 0) return false;
        pos += static_cast<size_t>(n);
    }
    return true;
}

// The test has no network or game socket. Its peer calls the service in-process.
struct Fixture final : tt::net::PairingLink {
    uint64_t current = 0;
    bool accountVerified() const override { return true; }
    bool gameVerified() const override { return true; }
    bool start(uint64_t id) override {
        current = id;
        return send("S");
    }
    bool redeem(uint64_t id, View device) override {
        current = id;
        return send(device);
    }
    bool handoff(View ticket) override { return send(ticket); }
    void abortRequest(uint64_t) override {}
};
} // namespace

int main() {
    struct stat info{};
    if (fstat(kPipe, &info) || !S_ISSOCK(info.st_mode)) return 1;
    Fixture link;
    tt::net::DevicePairing pairing(link);
    char code[10], device[43], result[1], ticket[43];
    if (!pairing.begin(0) || !readField(code) || !readField(device)) return 1;
    pairing.offer(link.current, 10, {code, 10}, {device, 43}, 300);
    if (!pairing.code()[0] || !send(pairing.code())) return 1;
    pairing.update(5010);
    if (!readField(result) || result[0] != 'P') return 1;
    pairing.pending(link.current, 5020);
    pairing.update(10020);
    if (!readField(ticket)) return 1;
    pairing.approved(link.current, 10030, {ticket, 43});
    return pairing.state() == tt::net::DevicePairing::State::HandedOff ? 0 : 1;
}
