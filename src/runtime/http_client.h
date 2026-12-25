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
// Closes the idle connections.
void httpClientDropIdle();

} // namespace saqut::rt
