// The discovery server with real sockets on loopback: two AoO clients find each other through it; relay messages and anything
// else get no answer and are forwarded nowhere
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "aoo.h"
#include "aoo_client.hpp"
#include "aoo_events.h"
#include "discovery_server.hpp"

using namespace jamzero::server;

#define CHECK(cond)                                                                \
    do {                                                                           \
        if (!(cond)) {                                                             \
            std::fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); \
            std::exit(1);                                                          \
        }                                                                          \
    } while (0)

namespace {

// Waits until `done()` or the timeout
template <typename F>
bool waitFor(F done, double seconds) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
    while (std::chrono::steady_clock::now() < end) {
        if (done()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return done();
}

// A musician's AoO client: connects to the server, joins a room, counts the other members it meets
struct Peer {
    AooClient::Ptr client;
    std::thread sendThread, receiveThread, runThread;
    std::atomic<int> connected{-1};  // 1 ok, 0 failed
    std::atomic<int> joined{-1};
    std::atomic<int> peers{0};
    std::string room, user;

    Peer() {
        client = AooClient::create();
        CHECK(client);
        client->setEventHandler(
            [](void* self, const AooEvent* e, AooThreadLevel) {
                if (e->type == kAooEventPeerJoin) static_cast<Peer*>(self)->peers.fetch_add(1);
            },
            this, kAooEventModeCallback);
        AooClientSettings settings;
        settings.portNumber = 0;
        CHECK(client->setup(settings) == kAooOk);
        sendThread = std::thread([this] { client->send(kAooInfinite); });
        receiveThread = std::thread([this] { client->receive(kAooInfinite); });
        runThread = std::thread([this] { client->run(kAooInfinite); });
    }
    ~Peer() {
        client->stop();
        sendThread.join();
        receiveThread.join();
        runThread.join();
    }

    void connect(uint16_t port, std::string roomName, std::string userName) {
        room = std::move(roomName);
        user = std::move(userName);
        AooClientConnect args;
        args.hostName = "127.0.0.1";
        args.port = port;
        client->connect(args, [](void* self, const AooRequest*, AooError result, const AooResponse*) {
            auto* p = static_cast<Peer*>(self);
            p->connected = result == kAooOk ? 1 : 0;
            if (result != kAooOk) return;
            AooClientJoinGroup join;
            join.groupName = p->room.c_str();
            join.userName = p->user.c_str();
            p->client->joinGroup(join, [](void* self2, const AooRequest*, AooError r, const AooResponse*) {
                static_cast<Peer*>(self2)->joined = r == kAooOk ? 1 : 0;
            }, p);
        }, this);
    }
};

// A plain UDP socket on loopback
struct Socket {
    int fd = -1;
    uint16_t port = 0;
    Socket() {
        fd = ::socket(AF_INET, SOCK_DGRAM, 0);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        ::bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a));
        socklen_t len = sizeof(a);
        ::getsockname(fd, reinterpret_cast<sockaddr*>(&a), &len);
        port = ntohs(a.sin_port);
        timeval tv{0, 300000};
        ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    }
    ~Socket() { ::close(fd); }
    void send(uint16_t to, const std::vector<uint8_t>& m) const {
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        a.sin_port = htons(to);
        ::sendto(fd, m.data(), m.size(), 0, reinterpret_cast<sockaddr*>(&a), sizeof(a));
    }
    bool receivedAnything() const {
        uint8_t buf[2048];
        return ::recv(fd, buf, sizeof(buf), 0) > 0;
    }
};

}  // namespace

int main() {
    DiscoveryServer server;
    std::string error;
    if (!server.open("127.0.0.1", 0, UdpLimits{}, &error)) {
        std::fprintf(stderr, "open: %s\n", error.c_str());
        return 1;
    }
    std::atomic<bool> done{false};
    std::thread tcp([&] { server.runTcp(); });
    std::thread udp([&] {
        while (!done) server.pollOnce(50);
    });

    {
        // Two musicians join the same room and learn each other's address through the server
        Peer a, b;
        a.connect(server.port(), "band", "a");
        b.connect(server.port(), "band", "b");
        CHECK(waitFor([&] { return a.joined == 1 && b.joined == 1; }, 10.0));
        CHECK(waitFor([&] { return a.peers >= 1 && b.peers >= 1; }, 10.0));
        CHECK(server.clientsConnected() == 2);
        const UdpCounters c = server.counters();
        CHECK(c.admitted > 0);  // the clients' address queries went through
        CHECK(c.replied > 0);

        // A relay message naming another socket: forwarded nowhere (the relay is off), no answer
        Socket attacker, victim;
        std::vector<uint8_t> relay{static_cast<uint8_t>(kAooMsgTypeRelay | kAooBinMsgDomainBit), kAooBinMsgCmdRelayIPv4,
                                   static_cast<uint8_t>(victim.port >> 8), static_cast<uint8_t>(victim.port), 127, 0, 0, 1, 'h', 'i'};
        attacker.send(server.port(), relay);
        std::vector<uint8_t> osc{'/', 'a', 'o', 'o', '/', 'r', 'e', 'l', 'a', 'y', 0, 0};
        attacker.send(server.port(), osc);
        attacker.send(server.port(), {'h', 'e', 'l', 'l', 'o'});
        CHECK(!victim.receivedAnything());
        CHECK(!attacker.receivedAnything());
        CHECK(server.counters().droppedNotDiscovery >= 3);
    }

    done = true;
    server.stop();
    udp.join();
    tcp.join();
    std::printf("test_discovery: ok\n");
    return 0;
}
