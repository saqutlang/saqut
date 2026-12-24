// The request line and the request target (docs/research/native-libraries.md §4): what llhttp
// accepts although the server must not, and the decoding of the path.
#pragma once

#include "runtime/http_request.h"

#include <string>
#include <string_view>

namespace saqut::rt {

// `method SP target SP HTTP/1.x`, single spaces, without the CRLF.
HttpRefusal checkRequestLine(std::string_view line);
// Splits an origin-form or `http://` target into the decoded path and the raw query; the authority
// of the absolute form is left in `authority` (empty for the origin form).
HttpRefusal splitTarget(std::string_view target, std::string &path, std::string &query,
                        std::string &authority);
// `host[:port]` or `[ipv6][:port]`: what a `Host` field may hold.
bool isValidAuthority(std::string_view authority);
// A non-empty run of the characters of a token (RFC 9110 §5.6.2).
bool isToken(std::string_view text);
bool equalsIgnoringCase(std::string_view text, std::string_view lowerCase);

} // namespace saqut::rt
