// `tcpListen` and `accept` (net.h).
#include "runtime/ffi.h"
#include "runtime/net.h"

#include "runtime/RuntimeFunctions.h"
#include "runtime/config.h"
#include "runtime/net_socket.h"
#include "runtime/net_table.h"
#include "runtime/watcher.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <cerrno>
#include <netinet/in.h>
#include <unistd.h>

namespace saqut::rt {

namespace {

// Bound and listening; -1 with `errno`.
int listenOn(const SocketAddress &address) {
    int descriptor = openTcpSocket(address.family());
    if (descriptor < 0)
        return -1;
    int on = 1, off = 0;
    // a restarted server gets its port at once; mutation 816: it has to wait
    if (compilerMutation() != 816)
        setsockopt(descriptor, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
    // "::" serves IPv4 too, whatever the system's default is; mutation 810
    if (address.family() == AF_INET6)
        setsockopt(descriptor, IPPROTO_IPV6, IPV6_V6ONLY, compilerMutation() == 810 ? &on : &off,
                   sizeof on);
    if (bind(descriptor, address.get(), address.size) != 0 || listen(descriptor, SOMAXCONN) != 0) {
        int error = errno;
        close(descriptor);
        errno = error;
        return -1;
    }
    return descriptor;
}

// What one try of `accept` came to.
enum class Accepted { Connection, Closed, Waited, Again, NoDescriptor, Failed };

// The pending connection's own network errors are not the listener's (accept(2)).
bool isTransient(int error) {
    switch (error) {
    case EINTR:
    case ECONNABORTED:
    case EPROTO:
    case ENETDOWN:
    case ENOPROTOOPT:
    case EHOSTDOWN:
    case ENONET:
    case EHOSTUNREACH:
    case EOPNOTSUPP:
    case ENETUNREACH:
    case EPERM:
        return true;
    default:
        return false;
    }
}

bool isShortage(int error) {
    return error == EMFILE || error == ENFILE || error == ENOBUFS || error == ENOMEM;
}

Accepted tryAccept(NetRecord &record, int &descriptor, SocketAddress &peer, std::string &why) {
    {
        std::lock_guard<std::mutex> lock(record.lock);
        if (record.descriptor < 0)
            return Accepted::Closed;
        peer.size = sizeof peer.storage;
        descriptor = accept4(record.descriptor, reinterpret_cast<sockaddr *>(&peer.storage),
                             &peer.size, SOCK_NONBLOCK | SOCK_CLOEXEC);
        if (descriptor >= 0)
            descriptor = moveAboveStandardStreams(descriptor);
        if (descriptor >= 0)
            return Accepted::Connection;
        if (errno != EAGAIN && errno != EWOULDBLOCK) {
            if (isTransient(errno))
                return Accepted::Again;
            // mutation 808: running out of descriptors is the caller's error
            if (isShortage(errno) && compilerMutation() != 808)
                return Accepted::NoDescriptor;
            why = errorText(errno);
            return Accepted::Failed;
        }
        if (armDescriptor(record.descriptor, IoDirection::Read) != WaitResult::Ready) {
            why = failedBecause(0, "the listener cannot be watched");
            return Accepted::Failed;
        }
    }
    awaitDescriptor();
    return Accepted::Waited;
}

// The connection stays in the kernel's queue and keeps the listener ready: waiting for it would
// spin. Sleeps in slices, so that `close` is seen soon.
void backOff(NetRecord &record, int milliseconds) {
    for (int slept = 0; slept < milliseconds; slept += 10) {
        {
            std::lock_guard<std::mutex> lock(record.lock);
            if (record.descriptor < 0)
                return;
        }
        rt_sleep(std::min(10, milliseconds - slept));
    }
}

int64_t addAccepted(int descriptor, const SocketAddress &peer) {
    sendWithoutDelay(descriptor);
    auto connection = std::make_shared<NetRecord>();
    connection->descriptor = descriptor;
    connection->transport = &plainTransport();
    formatAddress(peer, connection->remoteAddress, connection->remotePort);
    return netAdd(connection);
}

} // namespace

int64_t netListen(const std::string &address, int port, std::string &why) {
    // mutation 821: the port is cut to 16 bits
    if ((port < 0 || port > 65535) && compilerMutation() != 821) {
        why = failedBecause(kErrorArgument, "the port must be between 0 and 65535");
        return -1;
    }
    SocketAddress wanted;
    if (!parseNumericAddress(address, port, wanted)) {
        why = failedBecause(kErrorArgument, "not a numeric IP address");
        return -1;
    }
    int descriptor = listenOn(wanted);
    if (descriptor < 0) {
        why = errorText(errno);
        return -1;
    }
    auto listener = std::make_shared<NetRecord>();
    listener->kind = NetKind::Listener;
    listener->descriptor = descriptor;
    SocketAddress bound;
    bound.size = sizeof bound.storage;
    std::string ignored;
    if (getsockname(descriptor, reinterpret_cast<sockaddr *>(&bound.storage), &bound.size) == 0)
        formatAddress(bound, ignored, listener->localPort);
    return netAdd(listener);
}

int64_t netAccept(int64_t id, std::string &why) {
    std::shared_ptr<NetRecord> listener = netFind(id, NetKind::Listener);
    int backoff = 0;
    while (listener) {
        int descriptor = -1;
        SocketAddress peer;
        switch (tryAccept(*listener, descriptor, peer, why)) {
        case Accepted::Connection:
            return addAccepted(descriptor, peer);
        case Accepted::Closed:
            listener = nullptr;
            break;
        case Accepted::Waited:
            break;
        case Accepted::Again:
            rt_yield();
            break;
        case Accepted::NoDescriptor:
            backoff = std::clamp(backoff * 2, 5, config::kAcceptBackoffLimitMillis);
            backOff(*listener, backoff);
            break;
        case Accepted::Failed:
            return -1;
        }
    }
    if (compilerMutation() == 807) { // mutation 807: a closed listener is an error
        why = failedBecause(kErrorClosed, "the listener is closed");
        return -1;
    }
    return 0;
}

} // namespace saqut::rt
