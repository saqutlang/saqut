// The socket calls that net_listen.cpp and net_connect.cpp share: numeric addresses (IPv4 and
// IPv6), new descriptors, the text of an error.
#pragma once

#include <string>
#include <sys/socket.h>

namespace saqut::rt {

struct SocketAddress {
    sockaddr_storage storage{};
    socklen_t size = 0;
    const sockaddr *get() const { return reinterpret_cast<const sockaddr *>(&storage); }
    int family() const { return storage.ss_family; }
};

// `a.b.c.d` or an IPv6 address (with `%zone`); false for anything else, names included.
bool parseNumericAddress(const std::string &text, int port, SocketAddress &address);
// The text and the port of `address`; an IPv4 peer of an IPv6 socket is written as IPv4.
void formatAddress(const SocketAddress &address, std::string &text, int &port);
// A non-blocking `CLOEXEC` TCP socket above 2; -1 with `errno`.
int openTcpSocket(int family);
// The same conditions for a descriptor `accept4` returned.
int moveAboveStandardStreams(int descriptor);
void sendWithoutDelay(int descriptor);
std::string errorText(int error);

} // namespace saqut::rt
