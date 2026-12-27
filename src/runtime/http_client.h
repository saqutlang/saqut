// The client side of the std module `http`: one request over a `net` connection, its response read
// piece by piece, and the idle connections that are kept for the next request. No saQut object is
// known here (ffi_http_client.cpp copies). std/http.sqt builds the request and follows redirects.
#pragma once

#include "runtime/http_response_parser.h"

#include <cstdint>
#include <string>

namespace saqut::rt {

struct HttpClientRequest {
    std::string host; // a name or a numeric address, without brackets
    int port = 0;
    std::string bytes;       // the whole request
    bool head = false;       // `HEAD`: the response has no body
    bool repeatable = false; // may be sent again when a kept connection turns out to be dead
    int timeout = 0;         // milliseconds
    bool boundWhole = false; // `timeout` bounds the body too, not only the header section
};

// Sends and reads the header section of the response. The id of the response, -1 with `why`.
int64_t httpClientSend(const HttpClientRequest &request, std::string &why);
// False: there is no such response.
bool httpClientHead(int64_t id, HttpResponseData &response);
// At most `max` bytes of the body; none: it has ended.
bool httpClientRead(int64_t id, int64_t max, std::string &into, std::string &why);
// Ends the response; the connection is kept when the whole body was read, closed otherwise.
void httpClientClose(int64_t id);
// The same; true when there was such a response and no thread was reading it.
bool httpClientEnd(int64_t id);

// A response whose connection is read and written by the caller (HTTPS: std/http.sqt decrypts).
// The connection is the response's from here on: closed when it ends and when the time is over,
// never kept. `timeout` runs from now.
int64_t httpClientBegin(int64_t connection, bool head, int timeout, bool boundWhole);
// What the parser has: nothing yet, the whole header section, the whole response.
enum class HttpFed : int { Failed = -1, NeedHead = 0, HeadRead = 1, Complete = 2 };
// Decrypted bytes; `ended`: the peer closed the stream the proper way. A body above `limit`
// (negative: no limit) that is still kept here fails.
HttpFed httpClientFeed(int64_t id, const std::string &data, bool ended, int64_t limit,
                       std::string &why);
// At most `max` bytes of the body that has arrived, possibly none.
HttpFed httpClientTake(int64_t id, int64_t max, std::string &into, std::string &why);
// Before and after one `read` of the caller: one thread at a time, and the time limit of that
// read. `leave` is false when the response was closed meanwhile.
bool httpClientEnter(int64_t id, std::string &why);
bool httpClientLeave(int64_t id);
bool httpClientExpired(int64_t id);
// The connection of a response begun by the caller; 0 once it is closed or given back.
int64_t httpClientConnection(int64_t id);
// Closes the connection of a response whose caller cannot go on; the response stays to be closed.
void httpClientAbandon(int64_t id);
// Closes the idle connections.
void httpClientDropIdle();

} // namespace saqut::rt
