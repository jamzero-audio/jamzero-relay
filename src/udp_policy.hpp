#pragma once

#include <cstddef>
#include <cstdint>
#include <unordered_map>

namespace jamzero::server {

// IPv4 endpoint, host byte order
struct Endpoint {
    uint32_t ip = 0;
    uint16_t port = 0;
    bool operator==(const Endpoint& o) const noexcept { return ip == o.ip && port == o.port; }
};

struct EndpointHash {
    size_t operator()(const Endpoint& e) const noexcept { return (static_cast<size_t>(e.ip) << 16) ^ e.port; }
};

// What the UDP side accepts. A client only sends two short messages over UDP: its public-address query and pings. UDP sources
// can be forged, so the server only replies to a source it heard very recently (never to an address nobody wrote from), bounds
// what one source may send and what all replies together may cost.
struct UdpLimits {
    size_t maxSources = 4096;             // sources tracked at once; a new one beyond that is dropped
    double sourceTimeoutSeconds = 30.0;   // a source is forgotten after this long without a packet
    double packetsPerSecond = 10.0;       // per source (a client sends a query or a ping every few seconds; ASSUMED headroom)
    double burstSeconds = 2.0;            // bucket depth
    double replyWindowSeconds = 2.0;      // a reply only goes to a source heard within this time
    double replyPacketsPerSecond = 2000.0;  // all replies together
    double replyBytesPerSecond = 256000.0;  // all replies together (2 Mbit/s)
};

struct UdpCounters {
    uint64_t received = 0;
    uint64_t droppedNotDiscovery = 0;  // not a query or a ping (relay messages included: the relay is off)
    uint64_t droppedSourceRate = 0;
    uint64_t droppedTableFull = 0;
    uint64_t admitted = 0;
    uint64_t replied = 0;
    uint64_t droppedReplyUnknown = 0;  // a reply to an address not heard within the window
    uint64_t droppedReplyRate = 0;     // the global reply cap
};

class UdpPolicy {
public:
    explicit UdpPolicy(UdpLimits limits = {});

    // A query or a ping arrived from `src`: true if it may be handed to AoO's server
    bool admit(const Endpoint& src, double nowSeconds);
    // AoO's server wants to send `bytes` to `dst`: true if allowed
    bool mayReply(const Endpoint& dst, size_t bytes, double nowSeconds);
    // A datagram that is not a query or a ping
    void countNotDiscovery() noexcept {
        ++counters_.received;
        ++counters_.droppedNotDiscovery;
    }
    // Forgets the sources silent for longer than the timeout
    void expire(double nowSeconds);

    size_t sources() const noexcept { return table_.size(); }
    const UdpCounters& counters() const noexcept { return counters_; }
    const UdpLimits& limits() const noexcept { return limits_; }

private:
    struct Entry {
        double lastSeen = 0.0;
        double tokens = 0.0;
        double at = 0.0;
    };

    UdpLimits limits_;
    std::unordered_map<Endpoint, Entry, EndpointHash> table_;
    double replyPackets_ = 0.0, replyBytes_ = 0.0, replyAt_ = 0.0;
    UdpCounters counters_;
};

}  // namespace jamzero::server
