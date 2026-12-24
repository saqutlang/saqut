// The bytes of a response (docs/research/native-libraries.md §5): which fields a handler may give,
// the fields the library writes itself, and the answer to a refused request.
#pragma once

#include "runtime/http_server.h"

#include <string>

namespace saqut::rt {

// False: the status or a field is not allowed, `why` says which.
bool checkResponse(int status, const HttpFields &fields, std::string &why);
// `head`: the request was `HEAD`; `close`: the connection ends after this response.
std::string serializeResponse(int status, const HttpFields &fields, const std::string &body,
                              bool head, bool close);
std::string serializeRefusal(const HttpRefusal &refusal);

} // namespace saqut::rt
