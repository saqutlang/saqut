// Name resolution for `tcpConnect` on a pool of its own: `getaddrinfo` blocks and cannot be
// cancelled, so the caller waits on the descriptor watcher and leaves at its deadline while the
// query ends behind it.
#pragma once

#include "runtime/net_socket.h"

#include <cstdint>
#include <netdb.h>
#include <string>
#include <vector>

namespace saqut::rt {

// The addresses of `host` in the order the system gives them; false with `why`.
bool resolveHost(const std::string &host, int port, int64_t deadline,
                 std::vector<SocketAddress> &addresses, std::string &why);

using LookupFunction = int (*)(const char *, const char *, const addrinfo *, addrinfo **);
// For the tests: a name server that is slow, or names that need no network. Returns `getaddrinfo`
// results, so the list must be one that `freeaddrinfo` accepts.
void replaceLookupForTest(LookupFunction lookup);

} // namespace saqut::rt
