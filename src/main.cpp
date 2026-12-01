// jamzero-server: rooms and NAT traversal for JamZero, on AoO's server with its relay off (see README.md)
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <thread>

#include "discovery_server.hpp"

namespace {

volatile std::sig_atomic_t g_stop = 0;

void usage() {
    std::printf(
        "usage: jamzero-server [--bind HOST] [--port PORT] [--max-sources N] [--source-pps N]\n"
        "                      [--reply-pps N] [--reply-bps N] [--stats-every S]\n"
        "  --bind HOST        UDP address or name to bind (default: $JAMZERO_SERVER_BIND, else all IPv4 addresses;\n"
        "                     on Fly.io: fly-global-services). TCP always listens on all addresses.\n"
        "  --port PORT        TCP and UDP port (default 7078, AoO's server port)\n"
        "  --max-sources N    UDP sources tracked at once (default 4096)\n"
        "  --source-pps N     UDP packets per second from one source (default 10)\n"
        "  --reply-pps N      UDP replies per second, all together (default 2000)\n"
        "  --reply-bps N      UDP reply bytes per second, all together (default 256000)\n"
        "  --stats-every S    print counters every S seconds (default 60, 0: never)\n");
}

}  // namespace

int main(int argc, char** argv) {
    using namespace jamzero::server;
    const char* bindEnv = std::getenv("JAMZERO_SERVER_BIND");  // for hosts that set the environment more easily than arguments
    std::string host = bindEnv ? bindEnv : "";
    unsigned long port = 7078;
    double statsEvery = 60.0;
    UdpLimits limits;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        const auto next = [&]() -> const char* {
            if (i + 1 >= argc) {
                usage();
                std::exit(2);
            }
            return argv[++i];
        };
        if (a == "--bind") host = next();
        else if (a == "--port") port = std::strtoul(next(), nullptr, 10);
        else if (a == "--max-sources") limits.maxSources = std::strtoul(next(), nullptr, 10);
        else if (a == "--source-pps") limits.packetsPerSecond = std::atof(next());
        else if (a == "--reply-pps") limits.replyPacketsPerSecond = std::atof(next());
        else if (a == "--reply-bps") limits.replyBytesPerSecond = std::atof(next());
        else if (a == "--stats-every") statsEvery = std::atof(next());
        else {
            usage();
            return a == "--help" || a == "-h" ? 0 : 2;
        }
    }
    if (port == 0 || port > 65535 || limits.maxSources == 0 || limits.packetsPerSecond <= 0.0 || limits.replyPacketsPerSecond <= 0.0 ||
        limits.replyBytesPerSecond <= 0.0) {
        usage();
        return 2;
    }
    std::signal(SIGINT, [](int) { g_stop = 1; });
    std::signal(SIGTERM, [](int) { g_stop = 1; });

    DiscoveryServer server;
    std::string error;
    if (!server.open(host, static_cast<uint16_t>(port), limits, &error)) {
        std::fprintf(stderr, "jamzero-server: %s\n", error.c_str());
        return 1;
    }
    std::printf("jamzero-server: UDP %s:%u, TCP *:%u, relay off, %.0f UDP packets/s per source, replies capped at %.0f/s and %.0f bytes/s\n",
                host.empty() ? "*" : host.c_str(), static_cast<unsigned>(server.port()), static_cast<unsigned>(server.port()),
                limits.packetsPerSecond, limits.replyPacketsPerSecond, limits.replyBytesPerSecond);
    std::fflush(stdout);

    std::thread tcp([&] { server.runTcp(); });
    std::time_t nextStats = std::time(nullptr) + static_cast<std::time_t>(statsEvery);
    while (!g_stop) {
        server.pollOnce(200);
        if (statsEvery > 0 && std::time(nullptr) >= nextStats) {
            nextStats = std::time(nullptr) + static_cast<std::time_t>(statsEvery);
            size_t sources = 0;
            const UdpCounters c = server.counters(&sources);
            std::printf("stats: clients %llu, UDP sources %zu | received %llu, admitted %llu, replied %llu | dropped: not query or ping %llu, "
                        "source rate %llu, table full %llu, reply to unknown %llu, reply cap %llu\n",
                        static_cast<unsigned long long>(server.clientsConnected()), sources, static_cast<unsigned long long>(c.received),
                        static_cast<unsigned long long>(c.admitted), static_cast<unsigned long long>(c.replied),
                        static_cast<unsigned long long>(c.droppedNotDiscovery), static_cast<unsigned long long>(c.droppedSourceRate),
                        static_cast<unsigned long long>(c.droppedTableFull), static_cast<unsigned long long>(c.droppedReplyUnknown),
                        static_cast<unsigned long long>(c.droppedReplyRate));
            std::fflush(stdout);
        }
    }
    server.stop();
    tcp.join();
    std::printf("jamzero-server: stopped\n");
    return 0;
}
