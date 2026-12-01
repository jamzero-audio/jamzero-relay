#include "relay_policy.hpp"

#include <algorithm>

namespace jamzero::relay {

bool RelayPolicy::Bucket::take(size_t size, double now, const RelayLimits& l) noexcept {
    const double dt = std::max(0.0, now - at);
    at = now;
    packets = std::min(l.packetsPerSecond * l.burstSeconds, packets + dt * l.packetsPerSecond);
    bytes = std::min(l.bytesPerSecond * l.burstSeconds, bytes + dt * l.bytesPerSecond);
    if (packets < 1.0 || bytes < static_cast<double>(size)) return false;
    packets -= 1.0;
    bytes -= static_cast<double>(size);
    return true;
}

bool RelayPolicy::admit(const Endpoint& src, size_t bytes, double now) {
    ++counters_.received;
    auto it = table_.find(src);
    if (it == table_.end()) {
        if (table_.size() >= limits_.maxEndpoints) {
            ++counters_.droppedTableFull;
            return false;
        }
        Entry e;
        e.in = {limits_.packetsPerSecond * limits_.burstSeconds, limits_.bytesPerSecond * limits_.burstSeconds, now};
        e.out = e.in;
        it = table_.emplace(src, e).first;
    }
    it->second.lastSeen = now;
    if (!it->second.in.take(bytes, now, limits_)) {
        ++counters_.droppedSourceLimit;
        return false;
    }
    return true;
}

bool RelayPolicy::mayForward(const Endpoint& dst, size_t bytes, double now) {
    if (!limits_.allowPrivateDestinations && isPrivate(dst.ip)) {
        ++counters_.droppedPrivateDestination;
        return false;
    }
    auto it = table_.find(dst);
    if (it == table_.end() || now - it->second.lastSeen > limits_.endpointTimeoutSeconds) {
        ++counters_.droppedUnknownDestination;
        return false;
    }
    if (!it->second.out.take(bytes, now, limits_)) {
        ++counters_.droppedDestinationLimit;
        return false;
    }
    ++counters_.forwarded;
    return true;
}

void RelayPolicy::expire(double now) {
    for (auto it = table_.begin(); it != table_.end();) {
        if (now - it->second.lastSeen > limits_.endpointTimeoutSeconds) it = table_.erase(it);
        else ++it;
    }
}

bool RelayPolicy::isPrivate(uint32_t ip) noexcept {
    const auto in = [ip](uint32_t net, int bits) { return bits == 0 || (ip >> (32 - bits)) == (net >> (32 - bits)); };
    return in(0x00000000u, 8)        // 0.0.0.0/8
           || in(0x0A000000u, 8)     // 10.0.0.0/8
           || in(0x64400000u, 10)    // 100.64.0.0/10 (carrier-grade NAT)
           || in(0x7F000000u, 8)     // 127.0.0.0/8
           || in(0xA9FE0000u, 16)    // 169.254.0.0/16
           || in(0xAC100000u, 12)    // 172.16.0.0/12
           || in(0xC0A80000u, 16)    // 192.168.0.0/16
           || in(0xE0000000u, 3);    // multicast, reserved and broadcast (224.0.0.0 and up)
}

}  // namespace jamzero::relay
