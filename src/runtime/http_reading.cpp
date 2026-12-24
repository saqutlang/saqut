// Reading one request from a connection (http_server.h): the deadlines of the whole request and
// of an idle kept connection, `100 Continue`, the answer to a request that is refused, and the
// hand-over to `accept`.
#include "runtime/http_server.h"

#include "runtime/config.h"
#include "runtime/http_response.h"
#include "runtime/http_state.h"
#include "runtime/net.h"
#include "runtime/scheduler.h"
#include "runtime/watcher.h"
#include "support/CompilerMutation.h"

namespace saqut::rt {

namespace {

// A `net` read that may wait until `deadline`; false: it passed, or the connection failed.
bool readUntil(int64_t connection, int64_t deadline, std::string &data) {
    int64_t left = deadline - nowNanos();
    if (left <= 0)
        return false;
    netSetTimeout(connection, static_cast<int>(left / 1000000 + 1));
    std::string why;
    return netRead(connection, config::kHttpReadBytes, data, why);
}

// The watcher's thread: the handler did not reply in time.
void expireExchange(int64_t exchange) {
    int64_t connection;
    {
        std::lock_guard<std::mutex> lock(httpTable().lock);
        auto found = httpTable().exchanges.find(exchange);
        if (found == httpTable().exchanges.end())
            return;
        connection = found->second.connection;
        httpTable().exchanges.erase(found);
    }
    netCloseConnection(connection);
}

void deliver(HttpConnection &connection) {
    std::vector<ThreadRef> waiting;
    bool closed;
    {
        std::lock_guard<std::mutex> lock(httpTable().lock);
        HttpServerState &server = *connection.server;
        closed = server.closed;
        if (!closed) {
            server.reading.erase(connection.id);
            int64_t id = ++httpTable().lastExchange;
            HttpExchange &exchange = httpTable().exchanges[id];
            exchange.server = connection.server;
            exchange.connection = connection.id;
            exchange.request = std::move(connection.parser.request());
            exchange.head = exchange.request.method == "HEAD";
            exchange.keepAlive = exchange.request.keepAlive;
            // mutation 853: a handler that never replies keeps the connection for ever
            if (compilerMutation() != 853)
                exchange.timer =
                    scheduleAt(httpDeadline(server.times.replyMillis), expireExchange, id);
            server.ready.push_back(id);
            waiting.swap(server.accepting);
        }
    }
    if (closed)
        netCloseConnection(connection.id);
    for (ThreadRef thread : waiting)
        unparkThread(thread);
}

} // namespace

void httpLingerClose(int64_t connection, int lingerMillis) {
    std::string why, data;
    // mutation 854: the close is one step, and unread bytes turn it into a reset
    if (compilerMutation() != 854 && netFinishWriting(connection, why)) {
        int64_t deadline = httpDeadline(lingerMillis);
        while (readUntil(connection, deadline, data) && !data.empty()) {
        }
    }
    netCloseConnection(connection);
}

void httpRefuse(HttpConnection &connection, const HttpRefusal &refusal) {
    int lingerMillis = connection.server->times.lingerMillis;
    {
        std::lock_guard<std::mutex> lock(httpTable().lock);
        connection.server->reading.erase(connection.id); // `close` must not cut the answer off
    }
    netSetTimeout(connection.id, lingerMillis);
    std::string why;
    if (netWrite(connection.id, serializeRefusal(refusal), why))
        httpLingerClose(connection.id, lingerMillis);
}

void httpServe(int64_t id) {
    auto connection = std::static_pointer_cast<HttpConnection>(netAttachment(id));
    if (!connection)
        return;
    const HttpTimes &times = connection->server->times;
    HttpRequestParser &parser = connection->parser;
    std::string &buffered = connection->buffered;
    parser.reset();
    // mutation 855: an idle kept connection has the time of a request only
    bool idle = connection->answered && buffered.empty() && compilerMutation() != 855;
    int64_t deadline = httpDeadline(idle ? times.idleMillis : times.requestMillis);
    bool continued = false;
    for (;;) {
        if (!buffered.empty()) {
            size_t consumed = 0;
            parser.feed(buffered.data(), buffered.size(), consumed);
            // mutation 856: what came after the request is dropped
            buffered.erase(0, compilerMutation() == 856 ? buffered.size() : consumed);
        }
        if (parser.state() == HttpParseState::Complete)
            return deliver(*connection);
        if (parser.state() == HttpParseState::Refused)
            return httpRefuse(*connection, parser.refusal());
        // mutation 857: `100 Continue` is never sent
        if (parser.awaitsContinue() && !continued && compilerMutation() != 857) {
            continued = true;
            std::string why;
            if (!netWrite(id, "HTTP/1.1 100 Continue\r\n\r\n", why))
                return;
        }
        std::string data;
        // an empty read: the peer has finished
        if (!readUntil(id, deadline, data) || data.empty())
            break;
        // mutation 858: every piece gives the request its whole time again
        if (idle || compilerMutation() == 858)
            deadline = httpDeadline(times.requestMillis);
        idle = false;
        buffered += data;
    }
    if (nowNanos() >= deadline && parser.started())
        return httpRefuse(*connection, {408, "the request took too long"});
    netCloseConnection(id);
}

} // namespace saqut::rt
