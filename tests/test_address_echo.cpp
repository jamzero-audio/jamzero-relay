// The TCP address echo: PROXY v1 lines, and the server on loopback in both modes
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>

#include "address_echo.hpp"

using namespace jamzero::server;

#define CHECK(cond)                                                                \
    do {                                                                           \
        if (!(cond)) {                                                             \
            std::fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); \
            std::exit(1);                                                          \
        }                                                                          \
    } while (0)

namespace {

// Connects to the echo over IPv4 or IPv6 loopback, sends `send`, returns what came back
std::string ask(uint16_t port, bool v6, const std::string& send) {
    const int fd = ::socket(v6 ? AF_INET6 : AF_INET, SOCK_STREAM, 0);
    CHECK(fd >= 0);
    int ok;
    if (v6) {
        sockaddr_in6 a{};
        a.sin6_family = AF_INET6;
        a.sin6_addr = in6addr_loopback;
        a.sin6_port = htons(port);
        ok = ::connect(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a));
    } else {
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        a.sin_port = htons(port);
        ok = ::connect(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a));
    }
    CHECK(ok == 0);
    if (!send.empty()) CHECK(::send(fd, send.data(), send.size(), 0) == static_cast<ssize_t>(send.size()));
    std::string got;
    char buf[256];
    for (ssize_t n; (n = ::recv(fd, buf, sizeof(buf), 0)) > 0;) got.append(buf, static_cast<size_t>(n));
    ::close(fd);
    return got;
}

void proxyLines() {
    std::string s;
    CHECK(AddressEcho::parseProxyV1("PROXY TCP6 2001:861:5871:3a80::1 2a09:8280:1::1 51234 7079\r\n", s));
    CHECK(s == "2001:861:5871:3a80::1");
    CHECK(AddressEcho::parseProxyV1("PROXY TCP4 90.93.196.197 10.0.0.1 40000 7079\r\n", s));
    CHECK(s == "90.93.196.197");
    CHECK(AddressEcho::parseProxyV1("PROXY TCP6 ::ffff:1.2.3.4 ::1 1 2\r\n", s));
    CHECK(s == "1.2.3.4");
    for (const char* bad : {"PROXY UNKNOWN\r\n", "PROXY TCP4 1.2.3.4 5.6.7.8 1 2\n", "PROXY TCP4 1.2.3 5.6.7.8 1 2\r\n",
                            "PROXY TCP6 1.2.3.4 5.6.7.8 1 2\r\n", "PROXY TCP4 1.2.3.4 5.6.7.8 1\r\n", "GET / HTTP/1.1\r\n", ""}) {
        CHECK(!AddressEcho::parseProxyV1(bad, s));
    }
    CHECK(!AddressEcho::parseProxyV1("PROXY TCP6 " + std::string(120, '1') + " ::1 1 2\r\n", s));
}

void direct() {
    AddressEcho echo;
    std::string err;
    CHECK(echo.open(0, false, &err));
    std::thread t([&] { echo.run(); });
    CHECK(ask(echo.port(), true, "") == "JZADDR 1 ::1\n");
    CHECK(ask(echo.port(), false, "") == "JZADDR 1 127.0.0.1\n");  // IPv4-mapped given as IPv4
    echo.stop();
    t.join();
    CHECK(echo.answered() == 2);
}

void behindProxy() {
    AddressEcho echo;
    std::string err;
    CHECK(echo.open(0, true, &err));
    std::thread t([&] { echo.run(); });
    CHECK(ask(echo.port(), true, "PROXY TCP6 2a01:cb05::84c0 2a09::1 5000 7079\r\n") == "JZADDR 1 2a01:cb05::84c0\n");
    CHECK(ask(echo.port(), false, "hello\r\n").empty());  // not a PROXY line: closed unanswered
    CHECK(ask(echo.port(), true, std::string(200, 'x')).empty());  // no end of line within the limit
    echo.stop();
    t.join();
    CHECK(echo.answered() == 1);
    CHECK(echo.refused() == 2);
}

}  // namespace

int main() {
    proxyLines();
    direct();
    behindProxy();
    std::printf("test_address_echo: ok\n");
    return 0;
}
