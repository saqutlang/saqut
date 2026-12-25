// One HTTP request as the parser hands it over, and the limits that bound it
// (docs/research/native-libraries.md §4, DECISIONS.md K-148).
#pragma once

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace saqut::rt {

struct HttpLimits {
    size_t requestLineBytes = 8000; // above: 414
    size_t headerBytes = 64 * 1024; // header section, trailers, one chunk line: above: 431 / 400
    size_t headerCount = 100;       // above: 431
    size_t bodyBytes = 1024 * 1024; // decoded; above: 413
};

struct HttpRequestData {
    std::string method;
    std::string path;  // decoded once, holds no `..` name and no control byte
    std::string query; // as sent, without the `?`
    std::vector<std::pair<std::string, std::string>> headers; // names in lower case
    std::string body;
    std::string address; // of the peer, filled when the request is handed over
    bool http10 = false;
    bool keepAlive = false;
};

// Why a request is refused: the status of the answer and a short text for it.
struct HttpRefusal {
    int status = 0; // 0: not refused
    const char *reason = "";
};

} // namespace saqut::rt
