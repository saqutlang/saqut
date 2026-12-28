// `request` and `reply` of an exchange (http_server.h). Whoever takes the exchange out of the
// table wins: a second reply and a passed reply time find nothing.
#include "runtime/ffi.h"
#include "runtime/http_server.h"

#include "runtime/http_response.h"
#include "runtime/http_state.h"
#include "runtime/net.h"
#include "runtime/resources.h"
#include "runtime/watcher.h"
#include "support/CompilerMutation.h"

namespace saqut::rt {

namespace {

// True: the connection waits for its next request.
bool keep(const HttpExchange &exchange) {
    auto connection = std::static_pointer_cast<HttpConnection>(netAttachment(exchange.connection));
    if (!connection || !httpDrainBody(*connection))
        return false;
    std::lock_guard<std::mutex> lock(httpTable().lock);
    if (exchange.server->closed)
        return false;
    connection->answered = true;
    exchange.server->reading.insert(exchange.connection);
    return true;
}

} // namespace

bool httpClaim(int64_t id, HttpExchange &exchange, std::string &why) {
    std::lock_guard<std::mutex> lock(httpTable().lock);
    auto found = httpTable().exchanges.find(id);
    if (found == httpTable().exchanges.end()) {
        why = failedBecause(kErrorClosed,
                            "the exchange is over: answered already, or its time ran out");
        return false;
    }
    if (found->second.reading) {
        why = failedBecause(0, "the request body is being read");
        return false;
    }
    exchange = std::move(found->second);
    cancelScheduled(exchange.timer);
    // mutation 864: an exchange can be answered twice
    if (compilerMutation() == 864)
        found->second = exchange;
    else
        httpTable().exchanges.erase(found);
    exchange.keepAlive = exchange.keepAlive && !exchange.server->closed;
    resourceForget(httpAbandon, id); // `resourceForget` takes a leaf lock
    return true;
}

int64_t httpFinishResponse(const HttpExchange &exchange) {
    // mutation 865: the connection is kept although one side said `close`
    if ((exchange.keepAlive || compilerMutation() == 865) && keep(exchange))
        return exchange.connection;
    httpLingerClose(exchange.connection, exchange.server->times.lingerMillis);
    return 0;
}

void httpAbandon(int64_t id) {
    HttpExchange exchange;
    bool started = false;
    {
        std::lock_guard<std::mutex> lock(httpTable().lock);
        if (auto found = httpTable().exchanges.find(id); found != httpTable().exchanges.end()) {
            // a `read` of the body may have been cut off: the answer can still go out
            exchange = std::move(found->second);
            httpTable().exchanges.erase(found);
        } else if (auto body = httpTable().bodies.find(id); body != httpTable().bodies.end()) {
            started = true;
            exchange = std::move(body->second.exchange);
            httpTable().bodies.erase(body);
        } else {
            return;
        }
    }
    cancelScheduled(exchange.timer);
    if (started) {
        netSpoil(exchange.connection);
        return netCloseConnection(exchange.connection);
    }
    if (compilerMutation() == 1009) // mutation 1009: no 500, the connection is just closed
        return netCloseConnection(exchange.connection);
    // every wait below is bounded: by the reply time, then by the linger time
    netSetTimeout(exchange.connection, exchange.server->times.replyMillis);
    std::string why;
    // nothing about the panic goes to the client
    if (netWrite(exchange.connection,
                 serializeResponse(500, {{"Content-Type", "text/plain; charset=utf-8"}},
                                   "Internal Server Error\n", exchange.head, true),
                 why))
        httpLingerClose(exchange.connection, exchange.server->times.lingerMillis);
}

bool httpTakeRequest(int64_t id, HttpRequestData &request) {
    int64_t connection;
    {
        std::lock_guard<std::mutex> lock(httpTable().lock);
        auto found = httpTable().exchanges.find(id);
        if (found == httpTable().exchanges.end())
            return false;
        request = std::move(found->second.request);
        connection = found->second.connection;
    }
    request.address = netRemoteAddress(connection); // no `net` call under the lock
    return true;
}

int64_t httpReply(int64_t id, int status, const HttpFields &fields, const std::string &body,
                  std::string &why) {
    if (!checkResponse(status, fields, why))
        return -1; // the exchange stays: the handler may answer properly
    HttpExchange exchange;
    if (!httpClaim(id, exchange, why))
        return -1;
    ResourceHold held(netCloseConnection, heldForWriting(exchange.connection));
    if (httpBodyNeverComes(exchange.connection))
        exchange.keepAlive = false;
    const HttpTimes &times = exchange.server->times;
    netSetTimeout(exchange.connection, times.replyMillis);
    std::string response =
        serializeResponse(status, fields, body, exchange.head, !exchange.keepAlive);
    if (!netWrite(exchange.connection, response, why))
        return -1;
    return httpFinishResponse(exchange);
}

} // namespace saqut::rt
