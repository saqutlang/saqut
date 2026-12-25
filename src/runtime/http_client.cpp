// The responses of the client (http_client.h). One deadline is a timer that closes the connection:
// it wakes a connect, a write and a read alike, however slowly the bytes move.
#include "runtime/http_client.h"
#include "runtime/ffi.h"

#include "runtime/config.h"
#include "runtime/http_client_pool.h"
#include "runtime/net.h"
#include "runtime/resources.h"
#include "runtime/scheduler.h"
#include "runtime/watcher.h"
#include "support/CompilerMutation.h"

#include <atomic>
#include <memory>
#include <mutex>
#include <unordered_map>

namespace saqut::rt {

namespace {

struct Incoming {
    explicit Incoming(bool head) : parser(head) {}
    HttpResponseParser parser;
    std::string key;
    // 0: given back or closed. Atomic: `close` reads it while the reading thread lets go of it.
    std::atomic<int64_t> connection{0};
    uint64_t timer = 0;
    int64_t deadline = 0;
    int timeout = 0;
    bool boundWhole = false;
    bool leftover = false; // bytes after the response: the connection is of no further use
    bool busy = false;     // a thread is reading it
};

struct Table {
    std::mutex lock;
    std::unordered_map<int64_t, std::shared_ptr<Incoming>> responses;
    int64_t last = 0;
};

Table &table() {
    static Table *instance = new Table();
    return *instance;
}

void expire(int64_t connection) { netCloseConnection(connection); }

std::string timedOut(const Incoming &incoming, std::string why) {
    return incoming.deadline && nowNanos() >= incoming.deadline
               ? failedBecause(kErrorTimedOut, "timed out")
               : why;
}

void arm(Incoming &incoming) {
    // mutation 990: the time limit of a request is not kept
    if (compilerMutation() != 990)
        incoming.timer = scheduleAt(incoming.deadline, expire, incoming.connection);
}

void disarm(Incoming &incoming) {
    if (incoming.timer)
        cancelScheduled(incoming.timer);
    incoming.timer = 0;
}

// Closes or keeps the connection.
void release(Incoming &incoming, bool keep) {
    disarm(incoming);
    int64_t connection = incoming.connection.exchange(0); // whoever gets it closes it, once
    if (!connection)
        return;
    if (keep && !(incoming.deadline && nowNanos() >= incoming.deadline)) {
        netSetTimeout(connection, 0);
        httpPoolPut(incoming.key, connection);
    } else {
        netCloseConnection(connection);
    }
}

// One read from the connection into the parser; `silent`: nothing has arrived at all.
bool pull(Incoming &incoming, bool &silent, std::string &why) {
    std::string data;
    if (!netRead(incoming.connection, config::kHttpReadBytes, data, why))
        return false;
    if (data.empty()) {
        incoming.parser.finish();
    } else {
        silent = false;
        incoming.leftover = incoming.parser.feed(data.data(), data.size()) < data.size();
    }
    if (!incoming.parser.failed())
        return true;
    why = failedBecause(kErrorData, incoming.parser.failure());
    return false;
}

void releaseWhenComplete(Incoming &incoming) {
    if (incoming.parser.complete())
        release(incoming, incoming.parser.response().keepAlive && !incoming.leftover);
}

// Sends the request over `connection` and reads up to the end of the header section.
bool exchange(Incoming &incoming, const HttpClientRequest &request, bool &silent,
              std::string &why) {
    silent = true;
    netSetTimeout(incoming.connection, request.timeout);
    arm(incoming);
    if (!netWrite(incoming.connection, request.bytes, why))
        return false;
    while (!incoming.parser.headComplete())
        if (!pull(incoming, silent, why))
            return false;
    return true;
}

std::shared_ptr<Incoming> find(int64_t id) {
    std::lock_guard<std::mutex> lock(table().lock);
    auto found = table().responses.find(id);
    return found == table().responses.end() ? nullptr : found->second;
}

} // namespace

int64_t httpClientSend(const HttpClientRequest &request, std::string &why) {
    int64_t deadline = nowNanos() + request.timeout * 1000000ll;
    std::string key = request.host + ":" + std::to_string(request.port);
    for (int attempt = 0;; ++attempt) {
        auto incoming = std::make_shared<Incoming>(request.head);
        incoming->key = key;
        incoming->deadline = deadline;
        incoming->timeout = request.timeout;
        incoming->boundWhole = request.boundWhole;
        incoming->connection = attempt == 0 ? httpPoolTake(key) : 0;
        bool reused = incoming->connection != 0;
        if (!reused) {
            int64_t left = (deadline - nowNanos()) / 1000000;
            incoming->connection =
                netConnect(request.host, request.port, left < 1 ? 1 : static_cast<int>(left), why);
            if (incoming->connection < 0)
                return -1;
        }
        // the request's own connection, on behalf of the thread that asks
        ResourceHold held(netCloseConnection, incoming->connection);
        bool silent = true;
        if (!exchange(*incoming, request, silent, why)) {
            why = timedOut(*incoming, why);
            release(*incoming, false);
            // the server closed the kept connection just as we wrote; mutation 991
            if (reused && silent && request.repeatable && nowNanos() < deadline &&
                compilerMutation() != 991)
                continue;
            return -1;
        }
        if (!request.boundWhole) {
            disarm(*incoming);
            incoming->deadline = 0;
        }
        releaseWhenComplete(*incoming);
        std::lock_guard<std::mutex> lock(table().lock);
        int64_t id = ++table().last;
        table().responses[id] = incoming;
        resourceOpened(httpClientClose, id); // a leaf lock
        return id;
    }
}

bool httpClientHead(int64_t id, HttpResponseData &response) {
    auto incoming = find(id);
    if (!incoming)
        return false;
    response = incoming->parser.response();
    return true;
}

bool httpClientRead(int64_t id, int64_t max, std::string &into, std::string &why) {
    if (max < 1) {
        why = failedBecause(kErrorArgument, "`max` must be at least 1");
        return false;
    }
    std::shared_ptr<Incoming> incoming;
    {
        // found and marked in one step: `close` then knows who lets go of the connection
        std::lock_guard<std::mutex> lock(table().lock);
        auto found = table().responses.find(id);
        if (found == table().responses.end() || found->second->busy) {
            why = found == table().responses.end()
                      ? failedBecause(kErrorClosed, "the response is closed")
                      : "another thread is reading the response";
            return false;
        }
        incoming = found->second;
        incoming->busy = true;
    }
    std::string &body = incoming->parser.body();
    bool fine = true;
    while (fine && body.empty() && !incoming->parser.complete()) {
        bool silent;
        if (incoming->parser.failed()) {
            why = failedBecause(kErrorData, incoming->parser.failure());
            fine = false;
        } else if (!incoming->connection) {
            why = failedBecause(kErrorClosed, "the connection is closed");
            fine = false;
        } else {
            fine = pull(*incoming, silent, why);
        }
    }
    if (!fine) {
        why = timedOut(*incoming, why);
        release(*incoming, false);
    } else {
        size_t size = std::min(body.size(), static_cast<size_t>(max));
        into.assign(body, 0, size);
        body.erase(0, size);
        releaseWhenComplete(*incoming);
    }
    std::lock_guard<std::mutex> lock(table().lock);
    incoming->busy = false;
    return fine;
}

void httpClientClose(int64_t id) {
    std::shared_ptr<Incoming> incoming;
    bool busy;
    {
        std::lock_guard<std::mutex> lock(table().lock);
        auto found = table().responses.find(id);
        if (found == table().responses.end())
            return;
        incoming = found->second;
        busy = incoming->busy;
        table().responses.erase(found);
    }
    resourceForget(httpClientClose, id);
    if (busy) { // wakes the reader, which releases the record itself
        int64_t connection = incoming->connection.exchange(0);
        if (connection)
            netCloseConnection(connection);
    } else {
        release(*incoming, false);
    }
}

void httpClientDropIdle() { httpPoolClear(); }

} // namespace saqut::rt
