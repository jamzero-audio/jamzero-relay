// jamzero-relay: UDP relay for JamZero rooms whose direct path failed (see README.md)
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>

#include "relay_server.hpp"

namespace {

volatile std::sig_atomic_t g_stop = 0;

void usage() {
    std::printf(
        "usage: jamzero-relay [--bind HOST] [--port PORT] [--max-endpoints N] [--timeout S]\n"
        "                     [--pps N] [--bps N] [--allow-private] [--stats-every S]\n"
        "  --bind HOST         address or name to bind (default: all IPv4 addresses; on Fly.io: fly-global-services)\n"
        "  --port PORT         UDP port (default 7078, AoO's server port)\n"
        "  --max-endpoints N   senders tracked at once (default 512)\n"
        "  --timeout S         a sender is forgotten after S seconds of silence (default 10)\n"
        "  --pps N, --bps N    per endpoint and direction: packets/s (default 4000) and bytes/s (default 4000000)\n"
        "  --allow-private     also relay to private, loopback and link-local addresses (tests only)\n"
        "  --stats-every S     print counters every S seconds (default 60, 0: never)\n");
}

}  // namespace

int main(int argc, char** argv) {
    using namespace jamzero::relay;
    std::string host;
    unsigned long port = 7078;
    double statsEvery = 60.0;
    RelayLimits limits;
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
        else if (a == "--max-endpoints") limits.maxEndpoints = std::strtoul(next(), nullptr, 10);
        else if (a == "--timeout") limits.endpointTimeoutSeconds = std::atof(next());
        else if (a == "--pps") limits.packetsPerSecond = std::atof(next());
        else if (a == "--bps") limits.bytesPerSecond = std::atof(next());
        else if (a == "--allow-private") limits.allowPrivateDestinations = true;
        else if (a == "--stats-every") statsEvery = std::atof(next());
        else {
            usage();
            return a == "--help" || a == "-h" ? 0 : 2;
        }
    }
    if (port == 0 || port > 65535 || limits.maxEndpoints == 0 || limits.endpointTimeoutSeconds <= 0.0 || limits.packetsPerSecond <= 0.0 ||
        limits.bytesPerSecond <= 0.0) {
        usage();
        return 2;
    }

    std::signal(SIGINT, [](int) { g_stop = 1; });
    std::signal(SIGTERM, [](int) { g_stop = 1; });

    RelayServer relay;
    std::string error;
    if (!relay.open(host, static_cast<uint16_t>(port), limits, &error)) {
        std::fprintf(stderr, "jamzero-relay: %s\n", error.c_str());
        return 1;
    }
    std::printf("jamzero-relay: UDP %s:%u, %zu endpoints max, %.0f packets/s and %.0f bytes/s per endpoint%s\n",
                host.empty() ? "*" : host.c_str(), static_cast<unsigned>(relay.port()), limits.maxEndpoints, limits.packetsPerSecond,
                limits.bytesPerSecond, limits.allowPrivateDestinations ? ", private destinations allowed" : "");
    std::fflush(stdout);

    std::time_t nextStats = std::time(nullptr) + static_cast<std::time_t>(statsEvery);
    while (!g_stop) {
        relay.pollOnce(200);
        if (statsEvery > 0 && std::time(nullptr) >= nextStats) {
            nextStats = std::time(nullptr) + static_cast<std::time_t>(statsEvery);
            const auto& c = relay.policy().counters();
            std::printf("stats: endpoints %zu | received %llu, forwarded %llu | dropped: not relay %llu, source rate %llu, table full %llu, "
                        "unknown destination %llu, private destination %llu, destination rate %llu\n",
                        relay.policy().endpoints(), static_cast<unsigned long long>(c.received), static_cast<unsigned long long>(c.forwarded),
                        static_cast<unsigned long long>(c.droppedNotRelay), static_cast<unsigned long long>(c.droppedSourceLimit),
                        static_cast<unsigned long long>(c.droppedTableFull), static_cast<unsigned long long>(c.droppedUnknownDestination),
                        static_cast<unsigned long long>(c.droppedPrivateDestination), static_cast<unsigned long long>(c.droppedDestinationLimit));
            std::fflush(stdout);
        }
    }
    std::printf("jamzero-relay: stopped\n");
    return 0;
}
