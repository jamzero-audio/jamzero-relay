#pragma once

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

#include "udp_policy.hpp"

namespace jamzero::server {

// Rooms and NAT traversal for JamZero clients, on AoO's server with its relay off. TCP (AoO's own listener): clients log in,
// join groups (rooms) and learn each other's addresses. UDP (a socket of ours, filtered by UdpPolicy): only the public-address
// query and pings reach AoO; everything else, relay messages included, is dropped unanswered. The musicians' audio never goes
// through this server. Two threads: runTcp() (AoO's TCP loop) and a loop calling pollOnce() (UDP).
class DiscoveryServer {
public:
    DiscoveryServer();
    ~DiscoveryServer();
    DiscoveryServer(const DiscoveryServer&) = delete;
    DiscoveryServer& operator=(const DiscoveryServer&) = delete;

    // Binds `host` (an address or a name such as fly-global-services; empty: all) on `port` (0: any free port) for UDP, and
    // AoO's TCP listener on the same port
    bool open(const std::string& host, uint16_t port, const UdpLimits& limits, std::string* error);
    // Waits up to timeoutMs for UDP datagrams and handles what arrived; returns how many were read
    int pollOnce(int timeoutMs);
    // AoO's TCP loop: returns after stop()
    void runTcp();
    void stop();

    uint16_t port() const noexcept { return port_; }
    // A copy of the UDP counters and the number of sources tracked (safe from any thread)
    UdpCounters counters(size_t* sources = nullptr) const;
    uint64_t clientsConnected() const noexcept;

    // True for the only UDP messages a client sends the server: the address query and pings (OSC)
    static bool isDiscoveryMessage(const uint8_t* data, size_t size) noexcept;

private:
    struct Aoo;
    static int sendCallback(void* user, const uint8_t* data, int size, const void* address, uint32_t addrlen);
    double now() const;

    int fd_ = -1;
    uint16_t port_ = 0;
    double nextExpiry_ = 0.0;
    mutable std::mutex mutex_;  // the policy: UDP loop and AoO's TCP thread may both send
    std::unique_ptr<UdpPolicy> policy_;
    std::unique_ptr<Aoo> aoo_;
};

}  // namespace jamzero::server
