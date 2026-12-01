// The UDP rules of the discovery server, without sockets
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "discovery_server.hpp"
#include "udp_policy.hpp"

using namespace jamzero::server;

#define CHECK(cond)                                                                \
    do {                                                                           \
        if (!(cond)) {                                                             \
            std::fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); \
            std::exit(1);                                                          \
        }                                                                          \
    } while (0)

namespace {

const Endpoint kA{0x5DB8D822u, 40000};  // 93.184.216.34
const Endpoint kB{0x5DB8D823u, 40001};
const Endpoint kStranger{0x01020304u, 53};

void repliesOnlyToRecentSources() {
    UdpPolicy p;
    CHECK(!p.mayReply(kStranger, 40, 0.0));  // never heard: no reply (a forged query cannot aim replies at it)
    CHECK(p.admit(kA, 0.0));
    CHECK(p.mayReply(kA, 40, 0.5));
    CHECK(!p.mayReply(kA, 40, 2.6));  // heard more than 2 s ago
    CHECK(p.counters().replied == 1);
    CHECK(p.counters().droppedReplyUnknown == 2);
}

void boundsOneSource() {
    UdpLimits l;
    l.packetsPerSecond = 10.0;
    l.burstSeconds = 2.0;  // 20 at once
    UdpPolicy p(l);
    int admitted = 0;
    for (int i = 0; i < 100; ++i) admitted += p.admit(kA, 0.0) ? 1 : 0;
    CHECK(admitted == 20);
    CHECK(p.counters().droppedSourceRate == 80);
    CHECK(p.admit(kB, 0.0));  // another source has its own budget
    CHECK(p.admit(kA, 0.2));  // refilled: 2 packets after 0.2 s
    CHECK(p.admit(kA, 0.2));
    CHECK(!p.admit(kA, 0.2));
}

void capsAllReplies() {
    UdpLimits l;
    l.replyPacketsPerSecond = 100.0;
    l.replyBytesPerSecond = 1.0e9;
    l.burstSeconds = 1.0;
    l.maxSources = 1000;
    UdpPolicy p(l);
    int replied = 0;
    for (uint32_t i = 0; i < 300; ++i) {
        const Endpoint e{0x5DB8D800u + i, 40000};
        CHECK(p.admit(e, 0.0));
        replied += p.mayReply(e, 40, 0.0) ? 1 : 0;
    }
    CHECK(replied == 100);
    CHECK(p.counters().droppedReplyRate == 200);

    UdpLimits bytes = l;
    bytes.replyPacketsPerSecond = 1.0e6;
    bytes.replyBytesPerSecond = 1000.0;  // 25 replies of 40 bytes
    UdpPolicy q(bytes);
    CHECK(q.admit(kA, 0.0));
    int sent = 0;
    for (int i = 0; i < 100; ++i) sent += q.mayReply(kA, 40, 0.0) ? 1 : 0;
    CHECK(sent == 25);
}

void boundsTheTableAndForgets() {
    UdpLimits l;
    l.maxSources = 2;
    l.sourceTimeoutSeconds = 30.0;
    UdpPolicy p(l);
    CHECK(p.admit(kA, 0.0));
    CHECK(p.admit(kB, 0.0));
    CHECK(!p.admit(kStranger, 0.0));
    CHECK(p.counters().droppedTableFull == 1);
    p.expire(31.0);
    CHECK(p.sources() == 0);
    CHECK(p.admit(kStranger, 31.0));
}

void acceptsOnlyQueriesAndPings() {
    // OSC strings are null-padded to 4 bytes
    const uint8_t query[] = "/aoo/server/query\0\0\0,\0\0\0";
    const uint8_t ping[] = "/aoo/server/ping\0\0\0\0,\0\0\0";
    const uint8_t relay[] = "/aoo/relay\0\0,\0\0\0";
    const uint8_t longer[] = "/aoo/server/queryx\0\0,\0\0\0";
    const uint8_t login[] = "/aoo/server/login\0\0\0,\0\0\0";
    CHECK(DiscoveryServer::isDiscoveryMessage(query, sizeof(query)));
    CHECK(DiscoveryServer::isDiscoveryMessage(ping, sizeof(ping)));
    CHECK(!DiscoveryServer::isDiscoveryMessage(relay, sizeof(relay)));
    CHECK(!DiscoveryServer::isDiscoveryMessage(longer, sizeof(longer)));
    CHECK(!DiscoveryServer::isDiscoveryMessage(login, sizeof(login)));  // logins go over TCP
    const uint8_t binaryRelay[] = {0x84, 0x01, 0x1f, 0x90, 1, 2, 3, 4};
    CHECK(!DiscoveryServer::isDiscoveryMessage(binaryRelay, sizeof(binaryRelay)));
    uint8_t big[600] = {};
    std::memcpy(big, query, sizeof(query));
    CHECK(!DiscoveryServer::isDiscoveryMessage(big, sizeof(big)));
}

}  // namespace

int main() {
    repliesOnlyToRecentSources();
    boundsOneSource();
    capsAllReplies();
    boundsTheTableAndForgets();
    acceptsOnlyQueriesAndPings();
    std::printf("test_udp_policy: ok\n");
    return 0;
}
