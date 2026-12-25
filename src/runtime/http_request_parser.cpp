// HttpRequestParser (http_request_parser.h). The head is collected line by line and handed to
// llhttp in one piece; the body goes to llhttp as it arrives. Every limit is decided at a position
// in the stream, so the answer does not depend on how the bytes were cut.
#include "runtime/http_request_parser.h"

#include "runtime/http_head_check.h"
#include "runtime/http_target.h"
#include "support/CompilerMutation.h"

#include "llhttp.h"

#include <string>

namespace saqut::rt {

struct HttpRequestParser::Engine {
    llhttp_t parser;
    HttpRequestData request;
    std::string head, target, name, value;
    size_t lineStart = 0, headerStart = 0, lines = 0, bodyTotal = 0;
    bool skippedEmptyLine = false, inBody = false, complete = false, lastChunk = false;
    HttpHeadFacts facts;
    // Positions in the bytes after the head: how far they were read, and where the last byte of
    // decoded body ended.
    size_t bodyRead = 0, bodyAnchor = 0;
    const char *piece = nullptr;
    HttpRequestParser *owner = nullptr;

    static Engine &of(llhttp_t *parser) { return *static_cast<Engine *>(parser->data); }
    static const llhttp_settings_t &settings();

    // The framing around the body: chunk lines and trailers.
    bool framingTooLong(size_t position) {
        // mutation 843: a chunk line and the trailers have no limit
        if (position - bodyAnchor <= owner->limits_.headerBytes || compilerMutation() == 843)
            return false;
        if (lastChunk)
            owner->refuse(431, "the trailers are too large");
        else
            owner->refuse(400, "a chunk line is too long");
        return true;
    }

    static int onUrl(llhttp_t *parser, const char *at, size_t length) {
        of(parser).target.append(at, length);
        return 0;
    }
    static int onHeaderName(llhttp_t *parser, const char *at, size_t length) {
        if (!of(parser).inBody) // trailers are dropped
            of(parser).name.append(at, length);
        return 0;
    }
    static int onHeaderValue(llhttp_t *parser, const char *at, size_t length) {
        if (!of(parser).inBody)
            of(parser).value.append(at, length);
        return 0;
    }
    static int onHeaderEnd(llhttp_t *parser) {
        Engine &engine = of(parser);
        if (!engine.inBody)
            engine.request.headers.emplace_back(std::move(engine.name), std::move(engine.value));
        engine.name.clear();
        engine.value.clear();
        return 0;
    }
    static int onHeadersComplete(llhttp_t *parser) {
        Engine &engine = of(parser);
        engine.inBody = true;
        engine.request.method = llhttp_method_name(static_cast<llhttp_method_t>(parser->method));
        engine.request.http10 = parser->http_minor == 0;
        // HTTP/1.0 keep-alive is not supported: its connection closes after the answer.
        engine.request.keepAlive = !engine.request.http10 && llhttp_should_keep_alive(parser) != 0;
        // mutation 841: an HTTP/1.0 connection is kept
        if (compilerMutation() == 841)
            engine.request.keepAlive = llhttp_should_keep_alive(parser) != 0;
        HttpRefusal refusal =
            checkRequestHead(engine.request, engine.target, engine.owner->limits_, engine.facts);
        if (!refusal.status)
            return 0;
        engine.owner->refuse(refusal.status, refusal.reason);
        return -1;
    }
    static int onBody(llhttp_t *parser, const char *at, size_t length) {
        Engine &engine = of(parser);
        size_t position = engine.bodyRead + static_cast<size_t>(at - engine.piece);
        if (engine.framingTooLong(position))
            return -1;
        engine.bodyAnchor = position + length;
        // mutation 842: a chunked body has no limit
        engine.bodyTotal += length;
        if (engine.bodyTotal > engine.owner->limits_.bodyBytes &&
            compilerMutation() != 842) {
            engine.owner->refuse(413, "the body is too large");
            return -1;
        }
        engine.request.body.append(at, length);
        return 0;
    }
    static int onChunkHeader(llhttp_t *parser) {
        of(parser).lastChunk = parser->content_length == 0;
        return 0;
    }
    static int onMessageComplete(llhttp_t *parser) {
        of(parser).complete = true;
        return HPE_PAUSED; // the rest belongs to the next request
    }
};

const llhttp_settings_t &HttpRequestParser::Engine::settings() {
    static const llhttp_settings_t settings = [] {
        llhttp_settings_t made;
        llhttp_settings_init(&made);
        made.on_url = onUrl;
        made.on_header_field = onHeaderName;
        made.on_header_value = onHeaderValue;
        made.on_header_value_complete = onHeaderEnd;
        made.on_headers_complete = onHeadersComplete;
        made.on_body = onBody;
        made.on_chunk_header = onChunkHeader;
        made.on_message_complete = onMessageComplete;
        return made;
    }();
    return settings;
}

HttpRequestParser::HttpRequestParser(const HttpLimits &limits) : limits_(limits) { reset(); }
HttpRequestParser::~HttpRequestParser() = default;

void HttpRequestParser::reset() {
    engine_ = std::make_unique<Engine>();
    engine_->owner = this;
    llhttp_init(&engine_->parser, HTTP_REQUEST, &Engine::settings());
    engine_->parser.data = engine_.get();
    state_ = HttpParseState::NeedMore;
    refusal_ = {};
}

HttpRequestData &HttpRequestParser::request() { return engine_->request; }

bool HttpRequestParser::headComplete() const {
    return state_ != HttpParseState::Refused && engine_->inBody;
}

bool HttpRequestParser::awaitsContinue() const {
    return state_ == HttpParseState::NeedMore && engine_->facts.expectsContinue &&
           engine_->bodyRead == 0;
}

bool HttpRequestParser::started() const {
    return !engine_->head.empty() || engine_->skippedEmptyLine;
}

void HttpRequestParser::refuse(int status, const char *reason) {
    if (state_ == HttpParseState::Refused)
        return; // the first reason counts
    state_ = HttpParseState::Refused;
    refusal_ = {status, reason};
}

// llhttp stopped on its own: the status that fits its reason.
void HttpRequestParser::refuseEngineError() {
    llhttp_errno_t error = llhttp_get_errno(&engine_->parser);
    if (error == HPE_INVALID_METHOD)
        refuse(501, "unknown method"); // the request line is well formed: checked before
    else
        refuse(400, "malformed request");
}

void HttpRequestParser::parseHead() {
    Engine &engine = *engine_;
    llhttp_errno_t error = llhttp_execute(&engine.parser, engine.head.data(), engine.head.size());
    if (state_ == HttpParseState::Refused)
        return;
    if (engine.complete)
        state_ = HttpParseState::Complete;
    else if (error != HPE_OK || !engine.inBody)
        refuseEngineError();
}

// A line of the head has ended with CRLF.
void HttpRequestParser::endHeadLine() {
    Engine &engine = *engine_;
    size_t length = engine.head.size() - engine.lineStart - 2;
    if (engine.lineStart == 0) {
        if (length == 0) {
            // mutation 844: any number of empty lines may come first
            if (engine.skippedEmptyLine && compilerMutation() != 844)
                return refuse(400, "empty lines before the request");
            engine.skippedEmptyLine = true;
            engine.head.clear();
            return;
        }
        HttpRefusal refusal = checkRequestLine(std::string_view(engine.head).substr(0, length));
        if (refusal.status)
            return refuse(refusal.status, refusal.reason);
        engine.headerStart = engine.head.size();
    } else if (length == 0) {
        return parseHead();
    } else if (++engine.lines > limits_.headerCount && compilerMutation() != 846) {
        // mutation 846: any number of header lines
        return refuse(431, "too many header lines");
    }
    engine.lineStart = engine.head.size();
}

size_t HttpRequestParser::takeHead(const char *data, size_t size) {
    Engine &engine = *engine_;
    size_t taken = 0;
    while (taken < size && state_ == HttpParseState::NeedMore && !engine.inBody) {
        char c = data[taken++];
        bool afterReturn = engine.head.size() > engine.lineStart && engine.head.back() == '\r';
        // mutation 845: a bare LF or CR is left to llhttp, which skips some
        if ((c == '\n') != afterReturn && compilerMutation() != 845) {
            refuse(400, "a line must end with CR LF");
            break;
        }
        engine.head.push_back(c);
        if (engine.lineStart == 0) {
            size_t length =
                engine.head.size() - (c == '\r' || c == '\n' ? 1 : 0) - (c == '\n' ? 1 : 0);
            // mutation 847: the request line has no limit
            if (length > limits_.requestLineBytes && compilerMutation() != 847)
                refuse(414, "the request line is too long");
        } else if (engine.head.size() - engine.headerStart > limits_.headerBytes &&
                   compilerMutation() != 848) { // mutation 848: the header section has no limit
            refuse(431, "the header section is too large");
        }
        if (c == '\n' && state_ == HttpParseState::NeedMore)
            endHeadLine();
    }
    return taken;
}

size_t HttpRequestParser::takeBody(const char *data, size_t size) {
    Engine &engine = *engine_;
    engine.piece = data;
    llhttp_errno_t error = llhttp_execute(&engine.parser, data, size);
    size_t taken =
        error == HPE_OK ? size : static_cast<size_t>(llhttp_get_error_pos(&engine.parser) - data);
    if (state_ == HttpParseState::Refused)
        return taken;
    engine.bodyRead += taken;
    if (engine.framingTooLong(engine.bodyRead))
        return taken;
    // tiny chunks: the framing may not dwarf the body for ever
    if (engine.bodyRead > 8 * limits_.bodyBytes + limits_.headerBytes)
        refuse(413, "the body is too large");
    else if (engine.complete)
        state_ = HttpParseState::Complete;
    else if (error != HPE_OK)
        refuseEngineError();
    return taken;
}

HttpParseState HttpRequestParser::feed(const char *data, size_t size, size_t &consumed) {
    consumed = 0;
    if (state_ == HttpParseState::NeedMore && !engine_->inBody)
        consumed = takeHead(data, size);
    if (state_ == HttpParseState::NeedMore && engine_->inBody && consumed < size)
        consumed += takeBody(data + consumed, size - consumed);
    return state_;
}

} // namespace saqut::rt
