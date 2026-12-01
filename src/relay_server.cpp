#include "relay_server.hpp"

#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstring>

#include "aoo.h"
#include "aoo_server.hpp"

namespace jamzero::relay {

struct RelayServer::Aoo {
    AooServer::Ptr server;
};

namespace {

Endpoint toEndpoint(const sockaddr_in& a) { return {ntohl(a.sin_addr.s_addr), ntohs(a.sin_port)}; }

bool fail(std::string* error, const std::string& text) {
    if (error) *error = text;
    return false;
}

// AoO keeps process-wide state (memory pool, logging); initialized once
void initAoo() {
    static const bool done = [] {
        aoo_initialize(nullptr);
        return true;
    }();
    (void)done;
}

}  // namespace

RelayServer::RelayServer() = default;

RelayServer::~RelayServer() {
    aoo_.reset();
    if (fd_ >= 0) ::close(fd_);
}

bool RelayServer::isRelayMessage(const uint8_t* data, size_t size) noexcept {
    // Binary: first byte = relay type with the domain bit; OSC: the "/aoo/relay" address
    if (size >= 4 && data[0] == static_cast<uint8_t>(kAooMsgTypeRelay | kAooBinMsgDomainBit)) return true;
    static const char kOsc[] = kAooMsgDomain kAooMsgRelay;
    const size_t n = sizeof(kOsc) - 1;
    return size > n && std::memcmp(data, kOsc, n) == 0 && (data[n] == '\0' || data[n] == '/');
}

double RelayServer::now() const {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

bool RelayServer::open(const std::string& host, uint16_t port, const RelayLimits& limits, std::string* error) {
    initAoo();
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (!host.empty()) {
        addrinfo hints{};
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_DGRAM;
        addrinfo* res = nullptr;
        if (getaddrinfo(host.c_str(), nullptr, &hints, &res) != 0 || res == nullptr) return fail(error, "cannot resolve " + host);
        addr.sin_addr = reinterpret_cast<sockaddr_in*>(res->ai_addr)->sin_addr;
        freeaddrinfo(res);
    }
    fd_ = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (fd_ < 0) return fail(error, "socket() failed");
    if (::bind(fd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) return fail(error, "bind() failed: " + std::string(std::strerror(errno)));
    socklen_t len = sizeof(addr);
    ::getsockname(fd_, reinterpret_cast<sockaddr*>(&addr), &len);
    port_ = ntohs(addr.sin_port);

    policy_ = std::make_unique<RelayPolicy>(limits);
    aoo_ = std::make_unique<Aoo>();
    aoo_->server = AooServer::create();
    if (!aoo_->server) return fail(error, "AooServer::create failed");
    AooServerSettings settings;
    settings.options = kAooServerExternalUDPSocket;
    settings.portNumber = port_;
    settings.socketType = kAooSocketIPv4;
    settings.userData = this;
    settings.sendFunc = [](void* user, const AooByte* data, AooInt32 size, const void* address, AooAddrSize addrlen, AooFlag) -> AooInt32 {
        return static_cast<AooInt32>(sendCallback(user, data, size, address, addrlen));
    };
    if (aoo_->server->setup(settings) != kAooOk) return fail(error, "AooServer::setup failed (TCP port " + std::to_string(port_) + " taken?)");
    aoo_->server->setUseInternalRelay(kAooTrue);
    return true;
}

int RelayServer::sendCallback(void* user, const uint8_t* data, int size, const void* address, uint32_t addrlen) {
    auto* self = static_cast<RelayServer*>(user);
    if (addrlen < sizeof(sockaddr_in) || static_cast<const sockaddr*>(address)->sa_family != AF_INET) return -1;
    const auto& dst = *static_cast<const sockaddr_in*>(address);
    if (!self->policy_->mayForward(toEndpoint(dst), static_cast<size_t>(size), self->now())) return 0;
    return static_cast<int>(::sendto(self->fd_, data, static_cast<size_t>(size), 0, static_cast<const sockaddr*>(address), addrlen));
}

int RelayServer::pollOnce(int timeoutMs) {
    pollfd p{fd_, POLLIN, 0};
    const int ready = ::poll(&p, 1, timeoutMs);
    const double t = now();
    if (t >= nextExpiry_) {
        policy_->expire(t);
        nextExpiry_ = t + 1.0;
    }
    if (ready <= 0) return 0;
    int count = 0;
    uint8_t buf[AOO_MAX_PACKET_SIZE];
    for (;;) {
        sockaddr_in from{};
        socklen_t len = sizeof(from);
        const auto n = ::recvfrom(fd_, buf, sizeof(buf), MSG_DONTWAIT, reinterpret_cast<sockaddr*>(&from), &len);
        if (n <= 0) break;
        ++count;
        const size_t size = static_cast<size_t>(n);
        // Only a relay message makes its sender known (a valid destination); anything else is dropped unseen
        if (!isRelayMessage(buf, size)) {
            policy_->countNotRelay();
            continue;
        }
        if (!policy_->admit(toEndpoint(from), size, now())) continue;
        aoo_->server->handlePacket(buf, static_cast<AooInt32>(size), &from, len);
    }
    return count;
}

}  // namespace jamzero::relay
