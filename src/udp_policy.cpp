#include "udp_policy.hpp"

#include <algorithm>

namespace jamzero::server {

UdpPolicy::UdpPolicy(UdpLimits limits) : limits_(limits) {
    replyPackets_ = limits_.replyPacketsPerSecond * limits_.burstSeconds;
    replyBytes_ = limits_.replyBytesPerSecond * limits_.burstSeconds;
}

bool UdpPolicy::admit(const Endpoint& src, double now) {
    ++counters_.received;
    auto it = table_.find(src);
    if (it == table_.end()) {
        if (table_.size() >= limits_.maxSources) {
            ++counters_.droppedTableFull;
            return false;
        }
        it = table_.emplace(src, Entry{now, limits_.packetsPerSecond * limits_.burstSeconds, now}).first;
    }
    Entry& e = it->second;
    e.lastSeen = now;
    e.tokens = std::min(limits_.packetsPerSecond * limits_.burstSeconds, e.tokens + std::max(0.0, now - e.at) * limits_.packetsPerSecond);
    e.at = now;
    if (e.tokens < 1.0) {
        ++counters_.droppedSourceRate;
        return false;
    }
    e.tokens -= 1.0;
    ++counters_.admitted;
    return true;
}

bool UdpPolicy::mayReply(const Endpoint& dst, size_t bytes, double now) {
    const auto it = table_.find(dst);
    if (it == table_.end() || now - it->second.lastSeen > limits_.replyWindowSeconds) {
        ++counters_.droppedReplyUnknown;
        return false;
    }
    const double dt = std::max(0.0, now - replyAt_);
    replyAt_ = now;
    replyPackets_ = std::min(limits_.replyPacketsPerSecond * limits_.burstSeconds, replyPackets_ + dt * limits_.replyPacketsPerSecond);
    replyBytes_ = std::min(limits_.replyBytesPerSecond * limits_.burstSeconds, replyBytes_ + dt * limits_.replyBytesPerSecond);
    if (replyPackets_ < 1.0 || replyBytes_ < static_cast<double>(bytes)) {
        ++counters_.droppedReplyRate;
        return false;
    }
    replyPackets_ -= 1.0;
    replyBytes_ -= static_cast<double>(bytes);
    ++counters_.replied;
    return true;
}

void UdpPolicy::expire(double now) {
    for (auto it = table_.begin(); it != table_.end();) {
        if (now - it->second.lastSeen > limits_.sourceTimeoutSeconds) it = table_.erase(it);
        else ++it;
    }
}

}  // namespace jamzero::server
