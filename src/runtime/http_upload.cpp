// A request body that is read by the handler (http_server.h, `streamBodies`), and what happens to
// the part nobody read. While `read` runs the exchange cannot be answered, so the parser of the
// connection has one user at a time.
#include "runtime/ffi.h"
#include "runtime/http_server.h"

#include "runtime/config.h"
#include "runtime/http_state.h"
#include "runtime/net.h"
#include "runtime/scheduler.h"
#include "runtime/watcher.h"
#include "support/CompilerMutation.h"

#include <algorithm>

namespace saqut::rt {

namespace {

constexpr size_t kDrainBytes = 64 * 1024; // an unread body above this ends the connection

std::shared_ptr<HttpConnection> connectionOf(int64_t id) {
    return std::static_pointer_cast<HttpConnection>(netAttachment(id));
}

// Parses what is buffered, or reads more; false with `why`: the body cannot be completed.
bool advanceBody(HttpConnection &connection, int64_t deadline, std::string &why) {
    HttpRequestParser &parser = connection.parser;
    std::string &buffered = connection.buffered;
    if (!buffered.empty()) {
        size_t consumed = 0;
        parser.feed(buffered.data(), buffered.size(), consumed);
        buffered.erase(0, consumed);
    } else {
        // mutation 992: the client that waits for `100 Continue` is never told to go on
        if (parser.awaitsContinue() && !connection.continued && compilerMutation() != 992) {
            connection.continued = true;
            if (!netWrite(connection.id, "HTTP/1.1 100 Continue\r\n\r\n", why))
                return false;
        }
        std::string data;
        if (!httpReadUntil(connection.id, deadline, data)) {
            why = nowNanos() >= deadline ? failedBecause(kErrorTimedOut, "timed out")
                                         : failedBecause(kErrorClosed, "the connection is closed");
            netCloseConnection(connection.id);
            return false;
        }
        if (data.empty()) {
            why = failedBecause(kErrorClosed,
                                "the client closed the connection before the body was complete");
            netCloseConnection(connection.id);
            return false;
        }
        buffered = std::move(data);
    }
    if (parser.state() != HttpParseState::Refused)
        return true;
    why = failedBecause(kErrorData, parser.refusal().reason);
    return false;
}

// The handler's part; the exchange is marked as being read.
bool readSome(HttpConnection &connection, size_t max, std::string &into, std::string &why) {
    HttpRequestParser &parser = connection.parser;
    for (;;) {
        if (parser.state() == HttpParseState::Refused) {
            why = failedBecause(kErrorData, parser.refusal().reason);
            return false;
        }
        std::string &pending = parser.request().body;
        if (!pending.empty()) {
            size_t size = std::min(pending.size(), max);
            into.assign(pending, 0, size);
            pending.erase(0, size);
            return true;
        }
        if (parser.state() == HttpParseState::Complete)
            return true;
        if (!advanceBody(connection, httpDeadline(connection.server->times.requestMillis), why))
            return false;
    }
}

} // namespace

bool httpReadBody(int64_t id, int64_t max, std::string &into, std::string &why) {
    if (max < 1) {
        why = failedBecause(kErrorArgument, "`max` must be at least 1");
        return false;
    }
    int64_t connectionId;
    {
        std::lock_guard<std::mutex> lock(httpTable().lock);
        auto found = httpTable().exchanges.find(id);
        if (found == httpTable().exchanges.end() || found->second.reading) {
            why = found == httpTable().exchanges.end()
                      ? failedBecause(kErrorClosed,
                                      "the exchange is over: answered already, or its time ran out")
                      : failedBecause(0, "another thread is reading the request body");
            return false;
        }
        if (!found->second.server->streamBodies) {
            // mutation 1121: the error keeps the reason of an earlier call
            why = compilerMutation() == 1121
                      ? "the server does not stream bodies: the body is in `request.body`"
                      : failedBecause(kErrorArgument, "the server does not stream bodies: the body "
                                                      "is in `request.body`");
            return false;
        }
        found->second.reading = true;
        cancelScheduled(found->second.timer); // an upload may take longer than the reply time
        connectionId = found->second.connection;
    }
    auto connection = connectionOf(connectionId);
    bool fine = false;
    if (connection)
        fine = readSome(*connection, static_cast<size_t>(max), into, why);
    else
        why = failedBecause(kErrorClosed, "the connection is closed");
    std::lock_guard<std::mutex> lock(httpTable().lock);
    auto found = httpTable().exchanges.find(id);
    if (found != httpTable().exchanges.end()) {
        found->second.reading = false;
        found->second.timer = scheduleAt(httpDeadline(found->second.server->times.replyMillis),
                                         httpExpireExchange, id);
    }
    return fine;
}

bool httpBodyNeverComes(int64_t id) {
    auto connection = connectionOf(id);
    return connection && connection->server->streamBodies &&
           (connection->parser.state() == HttpParseState::Refused ||
            (connection->parser.awaitsContinue() && !connection->continued &&
             connection->buffered.empty()));
}

bool httpDrainBody(HttpConnection &connection) {
    HttpRequestParser &parser = connection.parser;
    if (!connection.server->streamBodies)
        return true;
    int64_t deadline = httpDeadline(connection.server->times.lingerMillis);
    size_t dropped = 0;
    std::string why;
    while (parser.state() == HttpParseState::NeedMore) {
        dropped += parser.request().body.size();
        parser.request().body.clear();
        if (dropped > kDrainBytes)
            return false;
        if (!advanceBody(connection, deadline, why))
            return false;
    }
    return parser.state() == HttpParseState::Complete;
}

} // namespace saqut::rt
