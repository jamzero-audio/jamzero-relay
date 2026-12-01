// The relay with real sockets on loopback: AoO binary relay messages between two clients, through AoO's server relay
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "aoo_defines.h"
#include "aoo_types.h"
#include "relay_server.hpp"

using namespace jamzero::relay;

#define CHECK(cond)                                                                \
    do {                                                                           \
        if (!(cond)) {                                                             \
            std::fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); \
            std::exit(1);                                                          \
        }                                                                          \
    } while (0)

namespace {

struct Client {
    int fd = -1;
    uint16_t port = 0;
    Client() {
        fd = ::socket(AF_INET, SOCK_DGRAM, 0);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        ::bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a));
        socklen_t len = sizeof(a);
        ::getsockname(fd, reinterpret_cast<sockaddr*>(&a), &len);
        port = ntohs(a.sin_port);
        timeval tv{0, 200000};
        ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    }
    ~Client() { ::close(fd); }

    // An AoO binary relay message: header (type, IPv4 command, port, address of the final destination), then the payload
    void relay(uint16_t relayPort, uint16_t toPort, const std::vector<uint8_t>& payload) const {
        std::vector<uint8_t> m{static_cast<uint8_t>(kAooMsgTypeRelay | kAooBinMsgDomainBit), kAooBinMsgCmdRelayIPv4,
                               static_cast<uint8_t>(toPort >> 8), static_cast<uint8_t>(toPort), 127, 0, 0, 1};
        m.insert(m.end(), payload.begin(), payload.end());
        send(relayPort, m);
    }
    void send(uint16_t relayPort, const std::vector<uint8_t>& m) const {
        sockaddr_in to{};
        to.sin_family = AF_INET;
        to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        to.sin_port = htons(relayPort);
        ::sendto(fd, m.data(), m.size(), 0, reinterpret_cast<sockaddr*>(&to), sizeof(to));
    }
    std::vector<uint8_t> receive() const {
        uint8_t buf[2048];
        const auto n = ::recv(fd, buf, sizeof(buf), 0);
        return n > 0 ? std::vector<uint8_t>(buf, buf + n) : std::vector<uint8_t>{};
    }
};

void pump(RelayServer& r) {
    for (int i = 0; i < 5; ++i) r.pollOnce(20);
}

}  // namespace

int main() {
    CHECK(RelayServer::isRelayMessage(reinterpret_cast<const uint8_t*>("/aoo/relay\0\0"), 12));
    CHECK(!RelayServer::isRelayMessage(reinterpret_cast<const uint8_t*>("/aoo/relayx\0"), 12));
    CHECK(!RelayServer::isRelayMessage(reinterpret_cast<const uint8_t*>("/aoo/server/query\0\0\0"), 20));

    RelayLimits limits;
    limits.allowPrivateDestinations = true;  // loopback
    RelayServer relay;
    std::string err;
    CHECK(relay.open("127.0.0.1", 0, limits, &err) || (std::fprintf(stderr, "%s\n", err.c_str()), false));

    Client a, b;
    const std::vector<uint8_t> payload{0xDE, 0xAD, 0xBE, 0xEF, 1, 2, 3};

    // B never talked to the relay: A's message to it is dropped (no reflection towards a stranger)
    a.relay(relay.port(), b.port, payload);
    pump(relay);
    CHECK(b.receive().empty());
    CHECK(relay.policy().counters().droppedUnknownDestination == 1);

    // Once B has sent a relay message itself, A's message reaches it, with the header naming A as the source
    b.relay(relay.port(), a.port, payload);
    pump(relay);
    const auto atA = a.receive();
    CHECK(atA.size() == 8 + payload.size());
    a.relay(relay.port(), b.port, payload);
    pump(relay);
    const auto atB = b.receive();
    CHECK(atB.size() == 8 + payload.size());
    CHECK(atB[0] == static_cast<uint8_t>(kAooMsgTypeRelay | kAooBinMsgDomainBit));
    CHECK(((atB[2] << 8) | atB[3]) == a.port);  // AoO's relay rewrote the address to the sender's
    CHECK(std::memcmp(atB.data() + 8, payload.data(), payload.size()) == 0);

    // Anything that is not a relay message gets no answer (no address queries, no signaling)
    const char query[] = "/aoo/server/query\0\0\0,\0\0\0";
    a.send(relay.port(), std::vector<uint8_t>(query, query + sizeof(query) - 1));
    pump(relay);
    CHECK(a.receive().empty());
    CHECK(relay.policy().counters().droppedNotRelay == 1);

    std::printf("test_relay_forward: ok (forwarded %llu)\n", static_cast<unsigned long long>(relay.policy().counters().forwarded));
    return 0;
}
