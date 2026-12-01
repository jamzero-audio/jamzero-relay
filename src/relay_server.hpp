#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "relay_policy.hpp"

namespace jamzero::relay {

// UDP relay for AoO clients whose direct path failed: owns an IPv4 UDP socket, applies RelayPolicy, and hands AoO relay
// messages (binary or OSC) to AoO's server relay, which rewrites the source address and forwards them. Nothing else is
// answered: no address queries, no signaling. AoO's server also opens a TCP listener on the same port; it is never served
// here, so expose only UDP. Single-threaded: call pollOnce() in a loop.
class RelayServer {
public:
    RelayServer();
    ~RelayServer();
    RelayServer(const RelayServer&) = delete;
    RelayServer& operator=(const RelayServer&) = delete;

    // Binds `host` (an address or a name such as fly-global-services; empty: all) on `port` (0: any free port)
    bool open(const std::string& host, uint16_t port, const RelayLimits& limits, std::string* error);
    // Waits up to timeoutMs for datagrams and relays what arrived; returns how many were read
    int pollOnce(int timeoutMs);

    uint16_t port() const noexcept { return port_; }
    const RelayPolicy& policy() const noexcept { return *policy_; }

    // True for an AoO relay message (what the relay accepts)
    static bool isRelayMessage(const uint8_t* data, size_t size) noexcept;

private:
    struct Aoo;
    static int sendCallback(void* user, const uint8_t* data, int size, const void* address, uint32_t addrlen);
    double now() const;

    int fd_ = -1;
    uint16_t port_ = 0;
    double nextExpiry_ = 0.0;
    std::unique_ptr<RelayPolicy> policy_;
    std::unique_ptr<Aoo> aoo_;
};

}  // namespace jamzero::relay
