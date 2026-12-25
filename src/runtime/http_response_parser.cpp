// HttpResponseParser (http_response_parser.h).
#include "runtime/http_response_parser.h"

#include "runtime/http_target.h"
#include "support/CompilerMutation.h"

#include "llhttp.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace saqut::rt {

namespace {

constexpr size_t kHeadBytes = 64 * 1024; // header section, one chunk line, trailers
constexpr size_t kHeadCount = 200;       // header lines
constexpr int kInterimLimit = 8;         // `1xx` responses before the final one

} // namespace

struct HttpResponseParser::Engine {
    llhttp_t parser;
    HttpResponseData data;
    std::string name, value, body, failure;
    bool headRequest = false, headComplete = false, complete = false;
    int interim = 0;
    size_t headBytes = 0;
    // Positions in the bytes after the header section: how far they were read, and where the last
    // byte of decoded body ended. The limit then holds wherever the bytes are cut.
    size_t bodyRead = 0, bodyAnchor = 0;
    const char *piece = nullptr;

    static Engine &of(llhttp_t *parser) { return *static_cast<Engine *>(parser->data); }
    static const llhttp_settings_t &settings();

    int fail(const char *reason) {
        if (failure.empty())
            failure = reason;
        return -1;
    }
    // Chunk lines and trailers: what lies between two bytes of body.
    bool framingTooLong(size_t position) {
        // mutation 988: chunk extensions and trailers of a response have no limit
        if (position - bodyAnchor <= kHeadBytes || compilerMutation() == 988)
            return false;
        fail("a chunk line or the trailers are too long");
        return true;
    }
    static int onHeaderName(llhttp_t *parser, const char *at, size_t length) {
        if (!of(parser).headComplete) // trailers are dropped
            of(parser).name.append(at, length);
        return 0;
    }
    static int onHeaderValue(llhttp_t *parser, const char *at, size_t length) {
        if (!of(parser).headComplete)
            of(parser).value.append(at, length);
        return 0;
    }
    static int onHeaderEnd(llhttp_t *parser) {
        Engine &engine = of(parser);
        if (engine.headComplete)
            return 0;
        std::transform(engine.name.begin(), engine.name.end(), engine.name.begin(),
                       [](unsigned char c) { return std::tolower(c); });
        size_t end = engine.value.find_last_not_of(" \t");
        engine.value.erase(end == std::string::npos ? 0 : end + 1);
        engine.data.headers.emplace_back(std::move(engine.name), std::move(engine.value));
        engine.name.clear();
        engine.value.clear();
        // mutation 986: a response may have any number of header lines
        if (engine.data.headers.size() > kHeadCount && compilerMutation() != 986)
            return engine.fail("too many header lines");
        return 0;
    }
    static int onHeadersComplete(llhttp_t *parser) {
        Engine &engine = of(parser);
        int status = parser->status_code;
        if (parser->http_major != 1 || status < 100 || status > 599)
            return engine.fail("not an HTTP/1.x response");
        if (status == 101)
            return engine.fail("the server switched protocols without being asked");
        if (status < 200)
            return 0; // interim: dropped in `onMessageComplete`
        for (const auto &[name, value] : engine.data.headers)
            if (name == "transfer-encoding" && !equalsIgnoringCase(value, "chunked"))
                return engine.fail("unsupported Transfer-Encoding");
        engine.data.status = status;
        engine.headComplete = true;
        return engine.headRequest ? 1 : 0;
    }
    static int onBody(llhttp_t *parser, const char *at, size_t length) {
        Engine &engine = of(parser);
        size_t position = engine.bodyRead + static_cast<size_t>(at - engine.piece);
        if (engine.framingTooLong(position))
            return -1;
        engine.bodyAnchor = position + length;
        engine.body.append(at, length);
        return 0;
    }
    static int onMessageComplete(llhttp_t *parser) {
        Engine &engine = of(parser);
        if (!engine.headComplete) { // an interim response
            engine.data.headers.clear();
            if (++engine.interim > kInterimLimit)
                return engine.fail("too many interim responses");
            return 0;
        }
        engine.data.keepAlive = parser->http_minor == 1 && llhttp_should_keep_alive(parser) != 0;
        engine.complete = true;
        return HPE_PAUSED;
    }
};

const llhttp_settings_t &HttpResponseParser::Engine::settings() {
    static const llhttp_settings_t settings = [] {
        llhttp_settings_t made;
        llhttp_settings_init(&made);
        made.on_header_field = onHeaderName;
        made.on_header_value = onHeaderValue;
        made.on_header_value_complete = onHeaderEnd;
        made.on_headers_complete = onHeadersComplete;
        made.on_body = onBody;
        made.on_message_complete = onMessageComplete;
        return made;
    }();
    return settings;
}

HttpResponseParser::HttpResponseParser(bool headRequest) : engine_(std::make_unique<Engine>()) {
    engine_->headRequest = headRequest;
    llhttp_init(&engine_->parser, HTTP_RESPONSE, &Engine::settings());
    engine_->parser.data = engine_.get();
}

HttpResponseParser::~HttpResponseParser() = default;

size_t HttpResponseParser::feed(const char *data, size_t size) {
    Engine &engine = *engine_;
    size_t taken = 0;
    while (taken < size && !engine.complete && engine.failure.empty()) {
        // the header section goes in line by line, so that its limit holds wherever bytes are cut
        size_t piece = size - taken;
        bool head = !engine.headComplete;
        if (head) {
            const void *end = std::memchr(data + taken, '\n', piece);
            if (end)
                piece = static_cast<const char *>(end) - (data + taken) + 1;
            engine.headBytes += piece;
            // mutation 987: the header section of a response has no limit
            if (engine.headBytes > kHeadBytes && compilerMutation() != 987) {
                engine.fail("the header section is too large");
                break;
            }
        }
        engine.piece = data + taken;
        llhttp_errno_t error = llhttp_execute(&engine.parser, data + taken, piece);
        if (error != HPE_OK && error != HPE_PAUSED) {
            const char *reason = llhttp_get_error_reason(&engine.parser);
            engine.fail(reason && *reason ? reason : "malformed response");
            break;
        }
        size_t used = error == HPE_OK
                          ? piece
                          : llhttp_get_error_pos(&engine.parser) - (data + taken);
        taken += used;
        if (!head) {
            engine.bodyRead += used;
            engine.framingTooLong(engine.bodyRead);
        }
    }
    return taken;
}

void HttpResponseParser::finish() {
    Engine &engine = *engine_;
    if (engine.complete || !engine.failure.empty())
        return;
    llhttp_finish(&engine.parser);
    if (engine.complete)
        engine.data.keepAlive = false;
    else
        engine.fail("the connection closed before the response was complete");
}

bool HttpResponseParser::headComplete() const { return engine_->headComplete; }
bool HttpResponseParser::complete() const { return engine_->complete; }
const std::string &HttpResponseParser::failure() const { return engine_->failure; }
const HttpResponseData &HttpResponseParser::response() const { return engine_->data; }
std::string &HttpResponseParser::body() { return engine_->body; }

} // namespace saqut::rt
