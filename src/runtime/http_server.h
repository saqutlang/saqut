// The operations of the std module `http` (docs/research/native-libraries.md §5). A server is a
// `net` listener plus this module's records; no saQut object is known here (ffi_http.cpp copies).
// A connection is read by a thread of its own until one request is complete; the request waits as
// an "exchange" for `accept`, and `reply` answers it. Nothing here calls into saQut.
#pragma once

#include "runtime/http_request.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace saqut::rt {

using HttpFields = std::vector<std::pair<std::string, std::string>>;

// The id of a listening server, -1 with the reason in `why`.
int64_t httpOpen(const std::string &address, int port, const std::vector<int64_t> &settings,
                 std::string &why);
int httpPort(int64_t server);
// From here on the server speaks TLS with this `SSL_CTX`, which it frees when it is gone; false:
// OpenSSL's functions cannot be found. Before the first connection is taken.
bool httpServeTls(int64_t server, void *context);
// The new context of an HTTPS server, for the connections taken from now on. When it is refused
// the context stays the caller's.
enum class HttpReplaced : int32_t { Done, Closed, Plain };
HttpReplaced httpReplaceTls(int64_t server, void *context);
// Waits for the next connection, and for room below the connection limit; 0: the server closed.
int64_t httpNextConnection(int64_t server);
// Reads one request from the connection: queues it, or answers the error and closes.
void httpServe(int64_t connection);
// Waits for the next request; 0: the server is closed.
int64_t httpAccept(int64_t server);
// Hands over the request of an exchange, once; false: the exchange is over.
bool httpTakeRequest(int64_t exchange, HttpRequestData &request);
// -1: refused, the reason in `why`; 0: sent and the connection is done; above 0: the id of the
// connection, which `httpServe` reads the next request from.
int64_t httpReply(int64_t exchange, int status, const HttpFields &fields, const std::string &body,
                  std::string &why);
// At most `max` bytes of a streamed request body; none: it has ended.
bool httpReadBody(int64_t exchange, int64_t max, std::string &into, std::string &why);

// Sends the header section and leaves the body to `httpBodyWrite`; false: the reason in `why`.
bool httpStart(int64_t exchange, int status, const HttpFields &fields, std::string &why);
bool httpBodyWrite(int64_t exchange, const std::string &data, std::string &why);
// Like `httpReply`: the connection to read the next request from, 0, or -1.
int64_t httpBodyClose(int64_t exchange, std::string &why);

// Answers 101 and hands the connection over to `net`: its id, or -1 with `why`.
int64_t httpUpgrade(int64_t exchange, const HttpFields &fields, std::string &why);

// The thread that had the exchange (or its body) died: a response that has not started is a 500,
// a started one loses its connection.
void httpAbandon(int64_t exchange);

// Stops listening, closes what waits for a request; a waiting `accept` returns.
void httpClose(int64_t server);

} // namespace saqut::rt
