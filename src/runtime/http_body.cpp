// A response body that is written piece by piece (http_server.h): in chunks, against a declared
// length, or until the close. A handler that stays silent for the reply time loses the connection.
#include "runtime/ffi.h"
#include "runtime/http_server.h"

#include "runtime/http_response.h"
#include "runtime/http_state.h"
#include "runtime/net.h"
#include "runtime/resources.h"
#include "runtime/watcher.h"
#include "support/CompilerMutation.h"

#include <cstdio>

namespace saqut::rt {

namespace {

constexpr const char *kClosedBody = "the body is closed, or its time ran out";

void arm(HttpOutgoingBody &body, int64_t id) {
    body.exchange.timer =
        scheduleAt(httpDeadline(body.exchange.server->times.replyMillis), httpExpireExchange, id);
}

// Takes the record for one writer; false with `why`.
bool take(int64_t id, size_t adding, HttpOutgoingBody &body, std::string &why) {
    std::lock_guard<std::mutex> lock(httpTable().lock);
    auto found = httpTable().bodies.find(id);
    if (found == httpTable().bodies.end()) {
        why = failedBecause(kErrorClosed, kClosedBody);
        return false;
    }
    HttpOutgoingBody &held = found->second;
    if (held.busy) {
        why = failedBecause(0, "another thread is writing the body");
        return false;
    }
    if (held.bodiless && adding > 0) {
        why = failedBecause(kErrorArgument, "this status has no body");
        return false;
    }
    // mutation 994: more than the declared length is sent
    if (held.framing >= 0 && !held.bodiless && compilerMutation() != 994 &&
        static_cast<int64_t>(adding) > held.framing - held.written) {
        why = failedBecause(kErrorArgument, "more than the declared Content-Length of " +
                                                std::to_string(held.framing));
        return false;
    }
    held.busy = true;
    cancelScheduled(held.exchange.timer);
    body = held;
    return true;
}

} // namespace

bool httpStart(int64_t id, int status, const HttpFields &fields, std::string &why) {
    int64_t length;
    if (!checkResponse(status, fields, why, &length))
        return false;
    HttpOutgoingBody body;
    if (!httpClaim(id, body.exchange, why))
        return false;
    HttpExchange &exchange = body.exchange;
    ResourceHold held(netCloseConnection, heldForWriting(exchange.connection));
    body.bodiless = status == 204 || status == 304;
    body.discarded = exchange.head;
    body.framing = length >= 0 ? length : exchange.http10 ? kHttpUntilClose : kHttpChunked;
    if (body.framing == kHttpUntilClose || httpBodyNeverComes(exchange.connection))
        exchange.keepAlive = false;
    netSetTimeout(exchange.connection, exchange.server->times.replyMillis);
    if (!netWrite(exchange.connection,
                  serializeResponseHead(status, fields, body.framing, !exchange.keepAlive), why))
        return false;
    std::lock_guard<std::mutex> lock(httpTable().lock);
    arm(body, id);
    httpTable().bodies[id] = std::move(body);
    return true;
}

bool httpBodyWrite(int64_t id, const std::string &data, std::string &why) {
    HttpOutgoingBody body;
    if (!take(id, data.size(), body, why))
        return false;
    // a writer with a copy of the body does not own it
    ResourceHold held(netCloseConnection, heldForWriting(body.exchange.connection));
    bool sent = true;
    // an empty chunk would end a chunked body; mutation 995
    if (!body.discarded && !body.bodiless && (!data.empty() || compilerMutation() == 995)) {
        if (body.framing == kHttpChunked) {
            char size[24];
            std::snprintf(size, sizeof size, "%zx\r\n", data.size());
            sent = netWrite(body.exchange.connection, size + data + "\r\n", why);
        } else {
            sent = netWrite(body.exchange.connection, data, why);
        }
    }
    std::lock_guard<std::mutex> lock(httpTable().lock);
    auto found = httpTable().bodies.find(id);
    if (found == httpTable().bodies.end())
        return sent;
    if (!sent) { // the client is gone: `net` has closed the connection
        httpTable().bodies.erase(found);
        resourceForget(httpAbandon, id);
        return false;
    }
    found->second.busy = false;
    found->second.written += static_cast<int64_t>(data.size());
    arm(found->second, id);
    return true;
}

int64_t httpBodyClose(int64_t id, std::string &why) {
    HttpOutgoingBody body;
    if (!take(id, 0, body, why))
        return -1;
    {
        std::lock_guard<std::mutex> lock(httpTable().lock);
        httpTable().bodies.erase(id);
    }
    resourceForget(httpAbandon, id);
    HttpExchange &exchange = body.exchange;
    ResourceHold held(netCloseConnection, heldForWriting(exchange.connection));
    if (!body.discarded && !body.bodiless) {
        // mutation 996: a body shorter than declared is taken for complete
        if (body.framing >= 0 && body.written < body.framing && compilerMutation() != 996) {
            why = failedBecause(kErrorArgument,
                                "only " + std::to_string(body.written) + " of the declared " +
                                    std::to_string(body.framing) + " bytes were written");
            netSpoil(exchange.connection);
            netCloseConnection(exchange.connection);
            return -1;
        }
        if (body.framing == kHttpChunked && !netWrite(exchange.connection, "0\r\n\r\n", why))
            return -1;
    }
    exchange.keepAlive = exchange.keepAlive && !exchange.server->closed;
    return httpFinishResponse(exchange);
}

} // namespace saqut::rt
