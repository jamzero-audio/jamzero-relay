#include "discovery_server.hpp"

#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstring>

#include "aoo.h"
#include "aoo_events.h"
#include "aoo_server.hpp"

namespace jamzero::server {

struct DiscoveryServer::Aoo {
    AooServer::Ptr server;
    std::atomic<int64_t> clients{0};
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

// An OSC message whose address is exactly `address` (then the null padding of OSC strings)
bool oscAddressIs(const uint8_t* data, size_t size, const char* address) noexcept {
    const size_t n = std::strlen(address);
    return size > n && std::memcmp(data, address, n) == 0 && data[n] == '\0';
}

}  // namespace

DiscoveryServer::DiscoveryServer() = default;

DiscoveryServer::~DiscoveryServer() {
    aoo_.reset();
    if (fd_ >= 0) ::close(fd_);
}

bool DiscoveryServer::isDiscoveryMessage(const uint8_t* data, size_t size) noexcept {
    if (size > 512) return false;  // both are a few dozen bytes
    return oscAddressIs(data, size, kAooMsgDomain kAooMsgServer kAooMsgQuery) || oscAddressIs(data, size, kAooMsgDomain kAooMsgServer kAooMsgPing);
}

double DiscoveryServer::now() const {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

bool DiscoveryServer::open(const std::string& host, uint16_t port, const UdpLimits& limits, std::string* error) {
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

    policy_ = std::make_unique<UdpPolicy>(limits);
    aoo_ = std::make_unique<Aoo>();
    aoo_->server = AooServer::create();
    if (!aoo_->server) return fail(error, "AooServer::create failed");
    // Connected clients, for the stats line
    aoo_->server->setEventHandler(
        [](void* user, const AooEvent* e, AooThreadLevel) {
            auto* a = static_cast<Aoo*>(user);
            if (e->type == kAooEventClientLogin) a->clients.fetch_add(1);
            else if (e->type == kAooEventClientLogout) a->clients.fetch_sub(1);
        },
        aoo_.get(), kAooEventModeCallback);
    AooServerSettings settings;
    settings.options = kAooServerExternalUDPSocket;  // UDP goes through our socket and policy; TCP is AoO's own listener
    settings.portNumber = port_;
    settings.socketType = kAooSocketIPv4;
    settings.userData = this;
    settings.sendFunc = [](void* user, const AooByte* data, AooInt32 size, const void* address, AooAddrSize addrlen, AooFlag) -> AooInt32 {
        return static_cast<AooInt32>(sendCallback(user, data, size, address, addrlen));
    };
    if (aoo_->server->setup(settings) != kAooOk) return fail(error, "AooServer::setup failed (TCP port " + std::to_string(port_) + " taken?)");
    aoo_->server->setUseInternalRelay(kAooFalse);  // the audio never goes through this server
    return true;
}

int DiscoveryServer::sendCallback(void* user, const uint8_t* data, int size, const void* address, uint32_t addrlen) {
    auto* self = static_cast<DiscoveryServer*>(user);
    if (addrlen < sizeof(sockaddr_in) || static_cast<const sockaddr*>(address)->sa_family != AF_INET) return -1;
    const auto& dst = *static_cast<const sockaddr_in*>(address);
    {
        std::lock_guard<std::mutex> lock(self->mutex_);
        if (!self->policy_->mayReply(toEndpoint(dst), static_cast<size_t>(size), self->now())) return 0;
    }
    return static_cast<int>(::sendto(self->fd_, data, static_cast<size_t>(size), 0, static_cast<const sockaddr*>(address), addrlen));
}

int DiscoveryServer::pollOnce(int timeoutMs) {
    pollfd p{fd_, POLLIN, 0};
    const int ready = ::poll(&p, 1, timeoutMs);
    const double t = now();
    if (t >= nextExpiry_) {
        std::lock_guard<std::mutex> lock(mutex_);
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
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!isDiscoveryMessage(buf, size)) {
                policy_->countNotDiscovery();
                continue;
            }
            if (!policy_->admit(toEndpoint(from), now())) continue;
        }
        aoo_->server->handlePacket(buf, static_cast<AooInt32>(size), &from, len);
    }
    return count;
}

void DiscoveryServer::runTcp() { aoo_->server->run(kAooInfinite); }

void DiscoveryServer::stop() {
    if (aoo_ && aoo_->server) aoo_->server->stop();
}

UdpCounters DiscoveryServer::counters(size_t* sources) const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (sources) *sources = policy_->sources();
    return policy_->counters();
}

uint64_t DiscoveryServer::clientsConnected() const noexcept {
    const int64_t n = aoo_ ? aoo_->clients.load() : 0;
    return n > 0 ? static_cast<uint64_t>(n) : 0;
}

}  // namespace jamzero::server
