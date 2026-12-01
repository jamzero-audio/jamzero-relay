// Unit tests of the relay policy (no sockets, no AoO)
#include <cstdio>
#include <cstdlib>

#include "relay_policy.hpp"

using namespace jamzero::relay;

#define CHECK(cond)                                                                \
    do {                                                                           \
        if (!(cond)) {                                                             \
            std::fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); \
            std::exit(1);                                                          \
        }                                                                          \
    } while (0)

namespace {

constexpr Endpoint kA{0x5DB8D822u, 40000};  // 93.184.216.34
constexpr Endpoint kB{0x08080808u, 50000};  // 8.8.8.8
constexpr Endpoint kVictim{0x01010101u, 53};

void onlyKnownDestinations() {
    RelayPolicy p;
    CHECK(p.admit(kA, 200, 0.0));
    CHECK(!p.mayForward(kVictim, 200, 0.0));  // never talked to us: no reflection
    CHECK(p.counters().droppedUnknownDestination == 1);
    CHECK(!p.mayForward(kB, 200, 0.0));
    CHECK(p.admit(kB, 200, 0.1));
    CHECK(p.mayForward(kB, 200, 0.1));
    CHECK(p.mayForward(kA, 200, 0.1));
    CHECK(p.counters().forwarded == 2);
}

void silentEndpointsExpire() {
    RelayLimits l;
    l.endpointTimeoutSeconds = 5.0;
    RelayPolicy p(l);
    CHECK(p.admit(kB, 100, 0.0));
    CHECK(p.mayForward(kB, 100, 4.9));
    CHECK(!p.mayForward(kB, 100, 5.2));  // stale even before expire() runs
    p.expire(5.2);
    CHECK(p.endpoints() == 0);
}

void privateDestinationsRefused() {
    for (uint32_t ip : {0x7F000001u, 0x0A000001u, 0xAC100001u, 0xC0A80101u, 0xA9FE0001u, 0x64400001u, 0xE0000001u, 0xFFFFFFFFu, 0x00000000u}) {
        CHECK(RelayPolicy::isPrivate(ip));
    }
    for (uint32_t ip : {kA.ip, kB.ip, 0xAC200001u /* 172.32.0.1 */, 0x64000001u /* 100.0.0.1 */}) CHECK(!RelayPolicy::isPrivate(ip));
    RelayPolicy p;
    const Endpoint lan{0xC0A80102u, 9000};
    CHECK(p.admit(lan, 100, 0.0));
    CHECK(!p.mayForward(lan, 100, 0.0));
    CHECK(p.counters().droppedPrivateDestination == 1);
    RelayLimits l;
    l.allowPrivateDestinations = true;
    RelayPolicy t(l);
    CHECK(t.admit(lan, 100, 0.0));
    CHECK(t.mayForward(lan, 100, 0.0));
}

void ratesAreBounded() {
    RelayLimits l;
    l.packetsPerSecond = 100.0;
    l.burstSeconds = 0.1;  // 10 packets of burst
    RelayPolicy p(l);
    int admitted = 0;
    for (int i = 0; i < 50; ++i) admitted += p.admit(kA, 100, 0.0) ? 1 : 0;
    CHECK(admitted == 10);
    CHECK(p.counters().droppedSourceLimit == 40);
    CHECK(p.admit(kA, 100, 0.05));  // 5 packets refilled after 50 ms
    // Bytes: a 1 MB/s bucket with 0.1 s of burst refuses a 200 kB datagram
    RelayLimits b;
    b.bytesPerSecond = 1.0e6;
    b.burstSeconds = 0.1;
    RelayPolicy q(b);
    CHECK(!q.admit(kB, 200000, 0.0));
    CHECK(q.admit(kB, 50000, 0.0));
}

void tableIsBounded() {
    RelayLimits l;
    l.maxEndpoints = 2;
    RelayPolicy p(l);
    CHECK(p.admit(kA, 10, 0.0));
    CHECK(p.admit(kB, 10, 0.0));
    CHECK(!p.admit(kVictim, 10, 0.0));
    CHECK(p.counters().droppedTableFull == 1);
    p.expire(100.0);
    CHECK(p.admit(kVictim, 10, 100.0));
}

}  // namespace

int main() {
    onlyKnownDestinations();
    silentEndpointsExpire();
    privateDestinationsRefused();
    ratesAreBounded();
    tableIsBounded();
    std::printf("test_relay_policy: ok\n");
    return 0;
}
