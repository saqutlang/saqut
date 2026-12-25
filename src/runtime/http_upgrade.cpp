// Handing a connection over to `net` after `101 Switching Protocols` (http_server.h): from then on
// this module knows nothing of it and the handler reads, writes and closes it.
#include "runtime/ffi.h"
#include "runtime/http_server.h"

#include "runtime/http_response.h"
#include "runtime/http_state.h"
#include "runtime/net.h"
#include "runtime/resources.h"

namespace saqut::rt {

int64_t httpUpgrade(int64_t id, const HttpFields &fields, std::string &why) {
    if (!checkResponse(200, fields, why))
        return -1;
    HttpExchange exchange;
    if (!httpClaim(id, exchange, why))
        return -1;
    auto connection = std::static_pointer_cast<HttpConnection>(netAttachment(exchange.connection));
    // bytes of the new protocol that are here already would be lost: a client has to wait for 101
    if (!connection || connection->parser.state() != HttpParseState::Complete ||
        !connection->buffered.empty()) {
        why = failedBecause(kErrorData, "the client sent data before the protocol was switched");
        netCloseConnection(exchange.connection);
        return -1;
    }
    // the exchange is gone from the list, and the write below may park
    ResourceHold held(netCloseConnection, exchange.connection);
    HttpFields all = fields;
    all.emplace_back("Connection", "Upgrade");
    netSetTimeout(exchange.connection, exchange.server->times.replyMillis);
    if (!netWrite(exchange.connection, serializeResponseHead(101, all, kHttpUntilClose, false),
                  why))
        return -1;
    netSetTimeout(exchange.connection, 0);
    if (auto attachment = netDetach(exchange.connection))
        attachment->closed(); // it no longer counts against the connection limit
    return exchange.connection;
}

} // namespace saqut::rt
