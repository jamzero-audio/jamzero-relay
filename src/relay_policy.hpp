#pragma once

#include <cstddef>
#include <cstdint>
#include <unordered_map>

namespace jamzero::relay {

// IPv4 endpoint, host byte order
struct Endpoint {
    uint32_t ip = 0;
    uint16_t port = 0;
    bool operator==(const Endpoint& o) const noexcept { return ip == o.ip && port == o.port; }
};

struct EndpointHash {
    size_t operator()(const Endpoint& e) const noexcept { return (static_cast<size_t>(e.ip) << 16) ^ e.port; }
};

// What the relay accepts. AoO's server relay forwards a relay packet to whatever address it names, so on its own it is an open
// UDP reflector; this policy only lets packets go to an endpoint that is itself talking to the relay (a client in a session),
// and bounds what one endpoint may send or receive.
struct RelayLimits {
    size_t maxEndpoints = 512;               // senders tracked at once; a new one beyond that is dropped
    double endpointTimeoutSeconds = 10.0;    // a sender is forgotten after this long without a packet
    double packetsPerSecond = 4000.0;        // per endpoint, each way (a relayed 64-frame stream is about 750/s per member)
    double bytesPerSecond = 4.0e6;           // per endpoint, each way
    double burstSeconds = 0.25;              // bucket depth
    bool allowPrivateDestinations = false;   // loopback, private, link-local, CGNAT, multicast (tests only)
};

struct RelayCounters {
    uint64_t received = 0;
    uint64_t droppedNotRelay = 0;      // not an AoO relay message
    uint64_t droppedSourceLimit = 0;   // the sender exceeded its rate
    uint64_t droppedTableFull = 0;
    uint64_t forwarded = 0;
    uint64_t droppedUnknownDestination = 0;  // the destination never talked to the relay (reflection attempt or stale peer)
    uint64_t droppedPrivateDestination = 0;
    uint64_t droppedDestinationLimit = 0;
};

class RelayPolicy {
public:
    explicit RelayPolicy(RelayLimits limits = {}) : limits_(limits) {}

    // A datagram arrived from `src`: true if it may be handed to the relay (the sender is then known for `endpointTimeoutSeconds`)
    bool admit(const Endpoint& src, size_t bytes, double nowSeconds);
    // The relay wants to send `bytes` to `dst`: true if allowed
    bool mayForward(const Endpoint& dst, size_t bytes, double nowSeconds);
    // Forgets the endpoints silent for longer than the timeout
    void expire(double nowSeconds);

    void countNotRelay() noexcept {
        ++counters_.received;
        ++counters_.droppedNotRelay;
    }
    size_t endpoints() const noexcept { return table_.size(); }
    const RelayCounters& counters() const noexcept { return counters_; }
    const RelayLimits& limits() const noexcept { return limits_; }

    // True for addresses a public relay must never send to
    static bool isPrivate(uint32_t ip) noexcept;

private:
    struct Bucket {
        double packets = 0.0, bytes = 0.0, at = 0.0;
        bool take(size_t size, double now, const RelayLimits& l) noexcept;
    };
    struct Entry {
        double lastSeen = 0.0;
        Bucket in, out;
    };

    RelayLimits limits_;
    std::unordered_map<Endpoint, Entry, EndpointHash> table_;
    RelayCounters counters_;
};

}  // namespace jamzero::relay
