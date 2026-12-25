// The bytes of a response (docs/research/native-libraries.md §5): which fields a handler may give,
// the fields the library writes itself, and the answer to a refused request.
#pragma once

#include "runtime/http_server.h"

#include <string>

namespace saqut::rt {

// False: the status or a field is not allowed, `why` says which.
// `length`: non-null when the handler may give `Content-Length`; it receives the value, or -1.
bool checkResponse(int status, const HttpFields &fields, std::string &why,
                   int64_t *length = nullptr);
// How the body of a response is delimited: by a length (>= 0), in chunks or by the close.
constexpr int64_t kHttpChunked = -1;
constexpr int64_t kHttpUntilClose = -2;
// The status line and the fields, with the empty line.
std::string serializeResponseHead(int status, const HttpFields &fields, int64_t framing,
                                  bool close);
// `head`: the request was `HEAD`; `close`: the connection ends after this response.
std::string serializeResponse(int status, const HttpFields &fields, const std::string &body,
                              bool head, bool close);
std::string serializeRefusal(const HttpRefusal &refusal);

} // namespace saqut::rt
