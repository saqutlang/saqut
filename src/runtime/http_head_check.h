// What the header fields of a request must satisfy (docs/research/native-libraries.md §4): the
// rules llhttp does not have, or has more loosely.
#pragma once

#include "runtime/http_request.h"

#include <string_view>

namespace saqut::rt {

struct HttpHeadFacts {
    bool expectsContinue = false; // `Expect: 100-continue` with a body to come
};

// `request` holds the method, the version and the fields as llhttp gave them; fills the path and
// the query from `target`, lower-cases the names, trims the values.
HttpRefusal checkRequestHead(HttpRequestData &request, std::string_view target,
                             const HttpLimits &limits, HttpHeadFacts &facts);

} // namespace saqut::rt
