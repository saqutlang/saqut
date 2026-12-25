// `tcpConnect` (net.h): the addresses of the host are tried in order, and one deadline bounds the
// lookup and all of them.
#include "runtime/ffi.h"
#include "runtime/net.h"

#include "runtime/abandon.h"
#include "runtime/net_resolve.h"
#include "runtime/net_socket.h"
#include "runtime/net_table.h"
#include "runtime/scheduler.h"
#include "runtime/watcher.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <cerrno>

namespace saqut::rt {

namespace {

struct ConnectingSocket : Abandonable {
    explicit ConnectingSocket(int descriptor) : descriptor(descriptor) {}
    void abandon() override { closeDescriptor(descriptor); } // the watcher waits for it
    const int descriptor;
};

// The connected descriptor, or -1 with `why`.
int connectTo(const SocketAddress &address, int64_t deadline, std::string &why) {
    int descriptor = openTcpSocket(address.family());
    if (descriptor < 0) {
        why = errorText(errno);
        return -1;
    }
    int error = connect(descriptor, address.get(), address.size) == 0 ? 0 : errno;
    bool timedOut = false;
    if (error == EINPROGRESS || error == EINTR) {
        AbandonGuard guard(std::make_shared<ConnectingSocket>(descriptor));
        WaitResult waited = armDescriptor(descriptor, IoDirection::Write, deadline);
        if (waited == WaitResult::Ready)
            waited = awaitDescriptor();
        timedOut = waited == WaitResult::TimedOut;
        socklen_t size = sizeof error;
        if (waited != WaitResult::Ready)
            error = EBADF; // the socket cannot be watched
        else if (getsockopt(descriptor, SOL_SOCKET, SO_ERROR, &error, &size) != 0)
            error = errno;
    }
    if (error != 0) {
        why = timedOut ? failedBecause(kErrorTimedOut, "timed out") : errorText(error);
        closeDescriptor(descriptor); // the watcher may still be busy with it
        return -1;
    }
    return descriptor;
}

int64_t addConnected(int descriptor, const SocketAddress &peer) {
    sendWithoutDelay(descriptor);
    auto connection = std::make_shared<NetRecord>();
    connection->descriptor = descriptor;
    connection->transport = &plainTransport();
    formatAddress(peer, connection->remoteAddress, connection->remotePort);
    return netAdd(connection);
}

} // namespace

int64_t netConnect(const std::string &host, int port, int timeout, std::string &why) {
    if (port < 1 || port > 65535) {
        why = failedBecause(kErrorArgument, "the port must be between 1 and 65535");
        return -1;
    }
    if (timeout < 1) {
        why = failedBecause(kErrorArgument, "the timeout must be positive");
        return -1;
    }
    if (host.empty() || host.find('\0') != std::string::npos) {
        why = failedBecause(kErrorArgument, "not a host name or address");
        return -1;
    }
    // mutation 812: the connection waits for as long as the system does
    int64_t deadline = compilerMutation() == 812 ? kNoDeadline : nowNanos() + timeout * 1000000ll;
    std::vector<SocketAddress> addresses(1);
    if (!parseNumericAddress(host, port, addresses[0]) &&
        !resolveHost(host, port, deadline, addresses, why))
        return -1;
    why = failedBecause(kErrorNoHost, "the host has no address");
    for (const SocketAddress &address : addresses) {
        if (nowNanos() >= deadline) {
            why = failedBecause(kErrorTimedOut, "timed out");
            break;
        }
        int descriptor = connectTo(address, deadline, why);
        if (descriptor >= 0)
            return addConnected(descriptor, address);
        if (compilerMutation() == 813) // mutation 813: only the first address is tried
            break;
    }
    return -1;
}

bool netLookup(const std::string &host, std::vector<std::string> &addresses, std::string &why) {
    if (host.empty() || host.find('\0') != std::string::npos) {
        why = failedBecause(kErrorArgument, "not a host name or address");
        return false;
    }
    std::vector<SocketAddress> found(1);
    if (!parseNumericAddress(host, 0, found[0]) &&
        !resolveHost(host, 0, nowNanos() + 30000 * 1000000ll, found, why))
        return false;
    for (const SocketAddress &address : found) {
        std::string text;
        int port = 0;
        formatAddress(address, text, port);
        if (std::find(addresses.begin(), addresses.end(), text) == addresses.end())
            addresses.push_back(text);
    }
    return true;
}

std::string netLocalAddress(int64_t connection) {
    std::shared_ptr<NetRecord> record = netFind(connection, NetKind::Connection);
    if (!record)
        return {};
    std::lock_guard<std::mutex> lock(record->lock);
    SocketAddress address;
    address.size = sizeof address.storage;
    std::string text;
    int port = 0;
    if (record->descriptor >= 0 &&
        getsockname(record->descriptor, reinterpret_cast<sockaddr *>(&address.storage),
                    &address.size) == 0)
        formatAddress(address, text, port);
    return text;
}

} // namespace saqut::rt
