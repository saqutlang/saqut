// The server side of TLS as a transport (net_transport.h, docs/research/https.md). The runtime
// does not link OpenSSL: the functions are those that the `extern` block of std/http.sqt has
// loaded, and the context with the certificate is built there.
#pragma once

#include "runtime/net_transport.h"

namespace saqut::rt {

// False: no loaded block has the functions. Must succeed once before the others are called.
bool tlsBind();
// Takes over the context for a server: only `http/1.1` is agreed to by ALPN. It is freed when
// nobody holds it here; OpenSSL keeps it for as long as a session of it lives.
std::shared_ptr<void> tlsServerContext(void *context);
// Null: OpenSSL could not make a session.
std::shared_ptr<Transport> tlsServerTransport(void *context);

} // namespace saqut::rt
