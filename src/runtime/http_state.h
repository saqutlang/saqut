// The records behind http_server.h. One lock guards all of them; it is never held over a `net`
// call, a wait or a saQut allocation. Order: this lock, then the watcher, then the scheduler.
#pragma once

#include "runtime/http_request_parser.h"
#include "runtime/isolate.h"
#include "runtime/net_table.h"

#include <deque>
#include <map>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

namespace saqut::rt {

struct HttpTimes {
    int requestMillis, idleMillis, replyMillis, lingerMillis;
};

struct HttpServerState {
    int64_t listener = 0;
    int port = 0;
    HttpTimes times{};
    size_t connectionLimit = 0;
    size_t openConnections = 0; // in the runtime: a handler that panics cannot forget to count
    bool closed = false;
    std::unordered_set<int64_t> reading; // connections that wait for (the rest of) a request
    std::deque<int64_t> ready;           // exchanges nobody has accepted yet
    std::vector<ThreadRef> accepting;    // threads parked in `accept`
};

// The state of one connection; lives in its `net` record. Only the thread that reads the
// connection touches `parser` and `buffered`.
struct HttpConnection : NetAttachment {
    std::shared_ptr<HttpServerState> server;
    int64_t id = 0;
    HttpRequestParser parser;
    std::string buffered;  // bytes of the next request that came early
    bool answered = false; // a reply went out: the connection is a kept one

    void closed() override;
};

// A request that waits for its reply.
struct HttpExchange {
    std::shared_ptr<HttpServerState> server;
    int64_t connection = 0;
    uint64_t timer = 0;
    bool head = false, keepAlive = false;
    HttpRequestData request;
};

struct HttpTable {
    std::mutex lock;
    std::map<int64_t, std::shared_ptr<HttpServerState>> servers;
    std::unordered_map<int64_t, HttpExchange> exchanges;
    int64_t lastServer = 0, lastExchange = 0;

    // Under `lock`; null: closed or never there.
    std::shared_ptr<HttpServerState> server(int64_t id) {
        auto found = servers.find(id);
        return found == servers.end() ? nullptr : found->second;
    }
};

HttpTable &httpTable(); // never destroyed, like the table of `net`

// Sends `response`, then closes in two steps (RFC 9112 §9.6): the outgoing direction first, then
// what still arrives is read and dropped for a short while, so that the peer gets the answer and
// not a reset.
void httpLingerClose(int64_t connection, int lingerMillis);
void httpRefuse(HttpConnection &connection, const HttpRefusal &refusal);
int64_t httpDeadline(int milliseconds);

} // namespace saqut::rt
