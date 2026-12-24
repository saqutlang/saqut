// Parses one HTTP response from bytes that arrive in any pieces; knows no socket. llhttp does the
// parsing in its strict mode (no lenient flag, ever; DECISIONS.md K-148); this class adds the size
// limits and refuses the length tricks. The body is handed on as it arrives.
#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace saqut::rt {

struct HttpResponseData {
    int status = 0;
    std::vector<std::pair<std::string, std::string>> headers; // names in lower case
    bool keepAlive = false; // the connection can carry another request after this response
};

class HttpResponseParser {
  public:
    // `headRequest`: the request was `HEAD`, so no body follows the header section.
    explicit HttpResponseParser(bool headRequest);
    ~HttpResponseParser();
    HttpResponseParser(const HttpResponseParser &) = delete;
    HttpResponseParser &operator=(const HttpResponseParser &) = delete;

    // Takes bytes up to the end of the response and returns how many. Stops early on a failure.
    size_t feed(const char *data, size_t size);
    // The peer has finished: ends a body that is delimited by the close, fails a cut-off one.
    void finish();

    bool headComplete() const;
    bool complete() const;
    bool failed() const { return !failure().empty(); }
    const std::string &failure() const;
    const HttpResponseData &response() const;
    // Decoded body bytes nobody has taken yet; the caller erases what it takes.
    std::string &body();

  private:
    struct Engine; // llhttp and its callbacks
    std::unique_ptr<Engine> engine_;
};

} // namespace saqut::rt
