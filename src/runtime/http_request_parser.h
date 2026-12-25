// Parses one request from bytes that arrive in any pieces; knows no socket. llhttp does the
// parsing in its strict mode (no lenient flag, ever; DECISIONS.md K-148); this class enforces
// around it what docs/research/native-libraries.md §4 demands and llhttp does not check: line
// ends, the request line, size limits, and (http_head_check.h) the header rules.
#pragma once

#include "runtime/http_request.h"

#include <cstdint>
#include <memory>

namespace saqut::rt {

enum class HttpParseState : uint8_t { NeedMore, Complete, Refused };

class HttpRequestParser {
  public:
    explicit HttpRequestParser(const HttpLimits &limits = {});
    ~HttpRequestParser();
    HttpRequestParser(const HttpRequestParser &) = delete;
    HttpRequestParser &operator=(const HttpRequestParser &) = delete;

    // Takes bytes up to the end of the request; `consumed` says how many. What is left belongs to
    // the next request. After `Complete` or `Refused` nothing more is taken until `reset`.
    HttpParseState feed(const char *data, size_t size, size_t &consumed);
    void reset();
    // Takes effect with the next `reset`.
    void setLimits(const HttpLimits &limits) { limits_ = limits; }
    // The header section has been accepted; the body may still be coming.
    bool headComplete() const;

    HttpParseState state() const { return state_; }
    HttpRequestData &request();
    const HttpRefusal &refusal() const { return refusal_; }
    // The client waits for `100 Continue`: the head is fine and no byte of the body has come.
    bool awaitsContinue() const;
    // Some byte of the request has arrived.
    bool started() const;

  private:
    struct Engine; // llhttp and its callbacks
    size_t takeHead(const char *data, size_t size);
    void endHeadLine();
    void parseHead();
    size_t takeBody(const char *data, size_t size);
    void refuse(int status, const char *reason);
    void refuseEngineError();

    HttpLimits limits_;
    HttpParseState state_ = HttpParseState::NeedMore;
    HttpRefusal refusal_;
    std::unique_ptr<Engine> engine_;
};

} // namespace saqut::rt
