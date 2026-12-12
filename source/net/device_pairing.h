#pragma once

#include <cstdint>
#include <cstring>
#include <string_view>

namespace tt::net {

// Optional, single-owner front-end flow. No stock socket implements this interface.
// The adapter must check both authenticated connections, copy borrowed data only
// into transient request buffers and erase those buffers on completion or abort.
// Completions are delivered on the owner thread, never from inside these calls.
// Abort must be safe even for a completed or failed request. The link outlives
// the flow and drops queued callbacks when it detaches.
class PairingLink {
public:
    virtual bool accountVerified() const = 0;
    virtual bool gameVerified() const = 0;
    virtual bool start(uint64_t request) = 0;
    virtual bool redeem(uint64_t request, std::string_view device) = 0;
    virtual bool handoff(std::string_view ticket) = 0;
    virtual void abortRequest(uint64_t request) = 0;

protected:
    ~PairingLink() = default;
};

class DevicePairing {
public:
    enum class State { Idle, Starting, Waiting, Polling, Cancelled, Expired, Failed, HandedOff };

    explicit DevicePairing(PairingLink& link) : link_(link) {}
    DevicePairing(const DevicePairing&) = delete;
    DevicePairing& operator=(const DevicePairing&) = delete;
    ~DevicePairing() { cancel(); }

    State state() const { return state_; }

    // Use elapsed milliseconds from a monotonic clock, never the game frame count.
    bool begin(uint64_t now) {
        if (active()) return false;
        if (!verified()) {
            finish(State::Failed);
            return false;
        }
        state_ = State::Starting;
        started_ = last_ = sent_ = now;
        lifetime_ = 300000;
        if (link_.start(++request_)) return true;
        finish(State::Failed);
        return false;
    }

    void cancel() {
        if (active()) finish(State::Cancelled);
    }

    // Call before drawing. Only the short code and remaining time belong on screen.
    void update(uint64_t now) {
        if (!check(now) || state_ != State::Waiting || now - sent_ < 5000) return;
        state_ = State::Polling;
        sent_ = now;
        if (!link_.redeem(++request_, {device_, sizeof(device_)})) finish(State::Failed);
    }

    const char* code() const { return code_; }
    unsigned secondsLeft() const {
        if (!code_[0]) return 0;
        return static_cast<unsigned>((lifetime_ - (last_ - started_) + 999) / 1000);
    }

    // All response views are borrowed. The caller owns and clears the transport buffers.
    void offer(uint64_t request, uint64_t now, std::string_view code,
               std::string_view device, unsigned expiresIn) {
        if (!accepts(request, State::Starting, now)) return;
        if (expiresIn == 0 || expiresIn > 300 || code.size() != 10 ||
            code.find_first_not_of("0123456789ABCDEF") != std::string_view::npos || !validGrant(device)) {
            finish(State::Failed);
            return;
        }
        // Starting the timer before the request subtracts the whole round trip.
        lifetime_ = expiresIn * 1000;
        if (!check(now)) return;
        std::memcpy(code_, code.data(), 10);
        std::memcpy(device_, device.data(), sizeof(device_));
        state_ = State::Waiting;
        sent_ = now;
    }

    // Only an explicit pending denial on redemption may be polled again.
    void pending(uint64_t request, uint64_t now) {
        if (!accepts(request, State::Polling, now)) return;
        state_ = State::Waiting;
        sent_ = now;
    }

    void approved(uint64_t request, uint64_t now, std::string_view ticket) {
        if (!accepts(request, State::Polling, now)) return;
        // The 30 s ticket goes straight to the verified game adapter, once.
        finish(validGrant(ticket) && link_.handoff(ticket) ? State::HandedOff : State::Failed);
    }

    void failed(uint64_t request) {
        if (request == request_ && inFlight()) finish(State::Failed);
    }

private:
    bool verified() const { return link_.accountVerified() && link_.gameVerified(); }
    bool inFlight() const { return state_ == State::Starting || state_ == State::Polling; }
    bool active() const { return inFlight() || state_ == State::Waiting; }
    static bool validGrant(std::string_view value) {
        return value.size() == 43 && value.find_first_not_of(
            "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") == std::string_view::npos;
    }

    bool check(uint64_t now) {
        if (!active()) return false;
        if (now < last_ || !verified()) {
            finish(State::Failed);
            return false;
        }
        if (now - started_ >= lifetime_ || (inFlight() && now - sent_ >= 30000)) {
            finish(State::Expired);
            return false;
        }
        last_ = now;
        return true;
    }

    bool accepts(uint64_t request, State expected, uint64_t now) {
        return request == request_ && state_ == expected && check(now);
    }

    void finish(State end) {
        const bool abort = inFlight() && (end == State::Cancelled || end == State::Expired || end == State::Failed);
        state_ = end;
        volatile char* bytes = device_;
        for (unsigned i = 0; i < sizeof(device_); ++i) bytes[i] = 0;
        std::memset(code_, 0, sizeof(code_));
        if (abort) link_.abortRequest(request_);
    }

    PairingLink& link_;
    uint64_t request_ = 0;
    uint64_t started_ = 0;
    uint64_t sent_ = 0; // last request time while in flight, response time while waiting
    uint64_t last_ = 0;
    unsigned lifetime_ = 0;
    State state_ = State::Idle;
    char code_[11]{};
    char device_[43]{};
};

} // namespace tt::net
