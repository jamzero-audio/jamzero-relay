#pragma once

#include <atomic>
#include <cstdint>
#include <string>

namespace jamzero::server {

// Address echo over TCP: every connection is answered "JZADDR 1 <address>\n" (the client's IP address as this server sees
// it, IPv4 or IPv6, no port) and closed. A JamZero node behind NAT66 or a firewall learns the public IPv6 address its peers
// must send to (Fly.io carries UDP over IPv4 only, TCP over IPv6 too). Behind a proxy that speaks the PROXY protocol v1
// (Fly.io's proxy_proto handler) the address is read from its header; otherwise it is the connection's peer.
// One thread (run()), non-blocking: at most kMaxClients at once, each given kTimeoutMs to send its header.
class AddressEcho {
public:
    static constexpr int kMaxClients = 64;
    static constexpr int kTimeoutMs = 2000;
    static constexpr size_t kMaxHeader = 107;  // the longest PROXY v1 line, "\r\n" included

    ~AddressEcho();
    // Listens on [::]:port, IPv4 too (0: any free port); proxyProtocol: every connection starts with a PROXY v1 line
    bool open(uint16_t port, bool proxyProtocol, std::string* error);
    void run();  // returns after stop()
    void stop() { stop_.store(true); }
    uint16_t port() const noexcept { return port_; }
    uint64_t answered() const noexcept { return answered_.load(); }
    uint64_t refused() const noexcept { return refused_.load(); }

    // The source address of a PROXY v1 line ("PROXY TCP4|TCP6 src dst sport dport\r\n"); false if malformed or UNKNOWN
    static bool parseProxyV1(const std::string& line, std::string& source);
    // The reply for an address
    static std::string reply(const std::string& address) { return "JZADDR 1 " + address + "\n"; }

private:
    int fd_ = -1;
    uint16_t port_ = 0;
    bool proxy_ = false;
    std::atomic<bool> stop_{false};
    std::atomic<uint64_t> answered_{0};
    std::atomic<uint64_t> refused_{0};
};

}  // namespace jamzero::server
