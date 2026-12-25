// The helpers of net_socket.h.
#include "runtime/net_socket.h"
#include "runtime/ffi.h"

#include "support/CompilerMutation.h"

#include <arpa/inet.h>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <unistd.h>

namespace saqut::rt {

bool parseNumericAddress(const std::string &text, int port, SocketAddress &address) {
    if (text.find('\0') != std::string::npos)
        return false;
    address = {};
    auto *four = reinterpret_cast<sockaddr_in *>(&address.storage);
    if (inet_pton(AF_INET, text.c_str(), &four->sin_addr) == 1) {
        four->sin_family = AF_INET;
        four->sin_port = htons(static_cast<uint16_t>(port));
        address.size = sizeof *four;
        return true;
    }
    if (text.find(':') == std::string::npos)
        return false; // `getaddrinfo` would take forms like "1" for an IPv4 address
    addrinfo hints{}, *found = nullptr;
    hints.ai_family = AF_INET6;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_NUMERICHOST;
    if (getaddrinfo(text.c_str(), nullptr, &hints, &found) != 0)
        return false;
    std::memcpy(&address.storage, found->ai_addr, found->ai_addrlen);
    address.size = found->ai_addrlen;
    reinterpret_cast<sockaddr_in6 *>(&address.storage)->sin6_port =
        htons(static_cast<uint16_t>(port));
    freeaddrinfo(found);
    return true;
}

void formatAddress(const SocketAddress &address, std::string &text, int &port) {
    char buffer[INET6_ADDRSTRLEN] = "";
    if (address.family() == AF_INET) {
        auto *four = reinterpret_cast<const sockaddr_in *>(&address.storage);
        inet_ntop(AF_INET, &four->sin_addr, buffer, sizeof buffer);
        port = ntohs(four->sin_port);
    } else {
        auto *six = reinterpret_cast<const sockaddr_in6 *>(&address.storage);
        // mutation 811: an IPv4 peer keeps its `::ffff:` form
        if (IN6_IS_ADDR_V4MAPPED(&six->sin6_addr) && compilerMutation() != 811)
            inet_ntop(AF_INET, six->sin6_addr.s6_addr + 12, buffer, sizeof buffer);
        else
            inet_ntop(AF_INET6, &six->sin6_addr, buffer, sizeof buffer);
        port = ntohs(six->sin6_port);
    }
    text = buffer;
}

int moveAboveStandardStreams(int descriptor) {
    if (descriptor < 0 || descriptor > 2)
        return descriptor;
    int moved = fcntl(descriptor, F_DUPFD_CLOEXEC, 3);
    int error = errno;
    close(descriptor);
    errno = error;
    return moved;
}

int openTcpSocket(int family) {
    // mutation 815: child processes inherit the socket
    int closeOnExec = compilerMutation() == 815 ? 0 : SOCK_CLOEXEC;
    return moveAboveStandardStreams(
        socket(family, SOCK_STREAM | SOCK_NONBLOCK | closeOnExec, IPPROTO_TCP));
}

void sendWithoutDelay(int descriptor) {
    int on = 1; // a `write` hands over a whole message: holding it back gains nothing
    setsockopt(descriptor, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
}

std::string errorText(int error) {
    char buffer[256];
    // the GNU form returns the text; every caller reports it, so the Error gets the errno too
    return failedBecause(error, strerror_r(error, buffer, sizeof buffer));
}

} // namespace saqut::rt
