#include "address_echo.hpp"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <cstring>
#include <vector>

namespace jamzero::server {

namespace {

int64_t nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// The text of an address, an IPv4-mapped IPv6 one as IPv4
std::string addressText(const sockaddr_storage& a) {
    char text[INET6_ADDRSTRLEN] = {};
    if (a.ss_family == AF_INET) {
        inet_ntop(AF_INET, &reinterpret_cast<const sockaddr_in&>(a).sin_addr, text, sizeof(text));
    } else if (a.ss_family == AF_INET6) {
        const auto& in6 = reinterpret_cast<const sockaddr_in6&>(a).sin6_addr;
        if (IN6_IS_ADDR_V4MAPPED(&in6)) inet_ntop(AF_INET, reinterpret_cast<const uint8_t*>(&in6) + 12, text, sizeof(text));
        else inet_ntop(AF_INET6, &in6, text, sizeof(text));
    }
    return text;
}

bool validAddress(const std::string& text, bool v6) {
    uint8_t buf[16];
    return inet_pton(v6 ? AF_INET6 : AF_INET, text.c_str(), buf) == 1;
}

}  // namespace

AddressEcho::~AddressEcho() {
    if (fd_ >= 0) ::close(fd_);
}

bool AddressEcho::parseProxyV1(const std::string& line, std::string& source) {
    if (line.size() > kMaxHeader || line.size() < 8 || line.compare(line.size() - 2, 2, "\r\n") != 0) return false;
    std::vector<std::string> parts;
    size_t at = 0;
    const std::string body = line.substr(0, line.size() - 2);
    while (at <= body.size()) {
        const size_t space = body.find(' ', at);
        parts.push_back(body.substr(at, space == std::string::npos ? std::string::npos : space - at));
        if (space == std::string::npos) break;
        at = space + 1;
    }
    if (parts.size() != 6 || parts[0] != "PROXY") return false;
    if (parts[1] != "TCP4" && parts[1] != "TCP6") return false;
    if (!validAddress(parts[2], parts[1] == "TCP6")) return false;
    source = parts[2];
    // An IPv4-mapped source given as TCP6 is IPv4
    if (source.rfind("::ffff:", 0) == 0 && validAddress(source.substr(7), false)) source = source.substr(7);
    return true;
}

bool AddressEcho::open(uint16_t port, bool proxyProtocol, std::string* error) {
    proxy_ = proxyProtocol;
    fd_ = ::socket(AF_INET6, SOCK_STREAM, 0);
    if (fd_ < 0) {
        if (error) *error = "address echo: socket() failed";
        return false;
    }
    const int off = 0, on = 1;
    ::setsockopt(fd_, IPPROTO_IPV6, IPV6_V6ONLY, &off, sizeof(off));
    ::setsockopt(fd_, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
    sockaddr_in6 addr{};
    addr.sin6_family = AF_INET6;
    addr.sin6_addr = in6addr_any;
    addr.sin6_port = htons(port);
    if (::bind(fd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || ::listen(fd_, 64) != 0) {
        if (error) *error = "address echo: cannot listen on port " + std::to_string(port);
        ::close(fd_);
        fd_ = -1;
        return false;
    }
    socklen_t len = sizeof(addr);
    if (::getsockname(fd_, reinterpret_cast<sockaddr*>(&addr), &len) == 0) port_ = ntohs(addr.sin6_port);
    ::fcntl(fd_, F_SETFL, ::fcntl(fd_, F_GETFL) | O_NONBLOCK);
    return true;
}

void AddressEcho::run() {
    struct Client {
        int fd;
        int64_t since;
        std::string peer;
        std::string header;
    };
    std::vector<Client> clients;
    const auto answer = [&](Client& c, const std::string& address) {
        const std::string r = reply(address);
        (void)::send(c.fd, r.data(), r.size(), 0);  // a few bytes into an empty send buffer: never partial in practice
        ++answered_;
    };
    while (!stop_.load()) {
        std::vector<pollfd> fds;
        fds.push_back({fd_, POLLIN, 0});
        for (const auto& c : clients) fds.push_back({c.fd, POLLIN, 0});
        ::poll(fds.data(), fds.size(), 200);
        const int64_t now = nowMs();
        // Clients: a header line (proxy mode) or nothing to wait for
        for (size_t i = 0; i < clients.size();) {
            Client& c = clients[i];
            bool done = false;
            if (fds[i + 1].revents & (POLLIN | POLLHUP | POLLERR)) {
                char buf[128];
                const ssize_t n = ::recv(c.fd, buf, sizeof(buf), 0);
                if (n <= 0) {
                    ++refused_;
                    done = true;
                } else {
                    c.header.append(buf, static_cast<size_t>(n));
                    const size_t end = c.header.find("\r\n");
                    std::string source;
                    if (end != std::string::npos) {
                        if (parseProxyV1(c.header.substr(0, end + 2), source)) answer(c, source);
                        else ++refused_;
                        done = true;
                    } else if (c.header.size() > kMaxHeader) {
                        ++refused_;
                        done = true;
                    }
                }
            }
            if (!done && now - c.since > kTimeoutMs) {
                ++refused_;
                done = true;
            }
            if (done) {
                ::close(c.fd);
                clients[i] = clients.back();
                clients.pop_back();
                fds[i + 1] = fds.back();  // keep the revents of the client moved into this place
                fds.pop_back();
            } else {
                ++i;
            }
        }
        if (fds[0].revents & POLLIN) {
            for (;;) {
                sockaddr_storage peer{};
                socklen_t len = sizeof(peer);
                const int c = ::accept(fd_, reinterpret_cast<sockaddr*>(&peer), &len);
                if (c < 0) break;
                if (!proxy_) {
                    Client client{c, now, addressText(peer), {}};
                    answer(client, client.peer);
                    ::close(c);
                    continue;
                }
                if (clients.size() >= static_cast<size_t>(kMaxClients)) {
                    ++refused_;
                    ::close(c);
                    continue;
                }
                ::fcntl(c, F_SETFL, ::fcntl(c, F_GETFL) | O_NONBLOCK);
                clients.push_back({c, now, addressText(peer), {}});
            }
        }
    }
    for (auto& c : clients) ::close(c.fd);
}

}  // namespace jamzero::server
