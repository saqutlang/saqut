// The records behind http_server.h. One lock guards all of them; it is never held over a `net`
// call, a wait or a saQut allocation. Order: this lock, then the watcher, then the scheduler.
#pragma once

#include "runtime/http_request_parser.h"
#include "runtime/isolate.h"
#include "runtime/net_table.h"
#include "support/CompilerMutation.h"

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
    HttpLimits limits;
    bool streamBodies = false;  // `accept` returns after the header section
    // of an HTTPS server (tls_transport.h); under the table's lock, `setCertificate` replaces it
    std::shared_ptr<void> tlsContext;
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
    std::string buffered;   // bytes of the next request that came early
    bool answered = false;  // a reply went out: the connection is a kept one
    bool continued = false; // `100 Continue` went out for the request being read

    void closed() override;
};

// A request that waits for its reply.
struct HttpExchange {
    std::shared_ptr<HttpServerState> server;
    int64_t connection = 0;
    uint64_t timer = 0;
    bool head = false, keepAlive = false, http10 = false;
    bool reading = false; // a thread is in `read` of the body: nobody may answer meanwhile
    HttpRequestData request;
};

// A response whose body is written piece by piece.
struct HttpOutgoingBody {
    HttpExchange exchange;
    int64_t framing = 0; // the declared length, or kHttpChunked / kHttpUntilClose
    int64_t written = 0;
    bool discarded = false; // `HEAD`: nothing of the body is sent
    bool bodiless = false;  // 204, 304: there is no body to write
    bool busy = false;      // a thread is writing it
};

struct HttpTable {
    std::mutex lock;
    std::map<int64_t, std::shared_ptr<HttpServerState>> servers;
    std::unordered_map<int64_t, HttpExchange> exchanges;
    std::unordered_map<int64_t, HttpOutgoingBody> bodies; // by the id of the exchange
    int64_t lastServer = 0, lastExchange = 0;

    // Under `lock`; null: closed or never there.
    std::shared_ptr<HttpServerState> server(int64_t id) {
        auto found = servers.find(id);
        return found == servers.end() ? nullptr : found->second;
    }
};

HttpTable &httpTable(); // never destroyed, like the table of `net`

// What a writer of a response holds listed (`ResourceHold`, resources.h): a claimed exchange is in
// no list, and the write may park. Mutation 1026: it is not listed (0 is no connection).
inline int64_t heldForWriting(int64_t connection) {
    return compilerMutation() == 1026 ? 0 : connection;
}

// Sends `response`, then closes in two steps (RFC 9112 §9.6): the outgoing direction first, then
// what still arrives is read and dropped for a short while, so that the peer gets the answer and
// not a reset.
void httpLingerClose(int64_t connection, int lingerMillis);
void httpRefuse(HttpConnection &connection, const HttpRefusal &refusal);
int64_t httpDeadline(int milliseconds);
// A `net` read that may wait until `deadline`; false: it passed, or the connection failed.
bool httpReadUntil(int64_t connection, int64_t deadline, std::string &data);
// The watcher's thread: the handler did not answer in time.
void httpExpireExchange(int64_t exchange);
// Takes the exchange out of the table; false: it is over, or its body is being read (`why`).
bool httpClaim(int64_t id, HttpExchange &exchange, std::string &why);
// After the last byte of a response: keeps the connection (its id) or closes it (0).
int64_t httpFinishResponse(const HttpExchange &exchange);
// The request has a body the handler did not read and the client has not started to send.
bool httpBodyNeverComes(int64_t connection);
// Reads what is left of the request body and drops it; false: too much, the connection ends.
bool httpDrainBody(HttpConnection &connection);

} // namespace saqut::rt
