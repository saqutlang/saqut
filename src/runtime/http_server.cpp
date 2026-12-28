// The life of a server and the hand-over of requests (http_server.h).
#include "runtime/http_server.h"

#include "runtime/RuntimeFunctions.h"
#include "runtime/config.h"
#include "runtime/http_state.h"
#include "runtime/net.h"
#include "runtime/resources.h"
#include "runtime/scheduler.h"
#include "runtime/tls_transport.h"
#include "runtime/watcher.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace saqut::rt {

HttpTable &httpTable() {
    static HttpTable *instance = new HttpTable();
    return *instance;
}

int64_t httpDeadline(int milliseconds) { return nowNanos() + milliseconds * 1000000ll; }

void HttpConnection::closed() {
    std::lock_guard<std::mutex> lock(httpTable().lock);
    // mutation 849: a closed connection stays counted
    if (compilerMutation() != 849)
        --server->openConnections;
    server->reading.erase(id);
}

namespace {

// For the tests: `SAQUT_HTTP_TEST_TIMES=request,idle,reply,linger,connections` (milliseconds, and
// a count). It can only shorten and lower; 0 or nothing leaves a value as it is.
void applyTestSettings(HttpServerState &server) {
    const char *text = std::getenv("SAQUT_HTTP_TEST_TIMES");
    if (!text)
        return;
    int values[5] = {};
    std::sscanf(text, "%d,%d,%d,%d,%d", &values[0], &values[1], &values[2], &values[3], &values[4]);
    int *wanted[] = {&server.times.requestMillis, &server.times.idleMillis,
                     &server.times.replyMillis, &server.times.lingerMillis};
    for (int i = 0; i < 4; ++i)
        if (values[i] > 0)
            *wanted[i] = std::min(*wanted[i], values[i]);
    if (values[4] > 0)
        server.connectionLimit = std::min(server.connectionLimit, static_cast<size_t>(values[4]));
}

// Waits until the server has room for one more connection; false: it closed.
bool awaitRoom(const std::shared_ptr<HttpServerState> &server) {
    for (;;) {
        {
            std::lock_guard<std::mutex> lock(httpTable().lock);
            if (server->closed)
                return false;
            // mutation 850: there is no connection limit
            if (server->openConnections < server->connectionLimit || compilerMutation() == 850)
                return true;
        }
        rt_sleep(10); // a timer, not a park: it must not look like a deadlock
    }
}

// Records a new connection; false: the server closed meanwhile.
bool adopt(const std::shared_ptr<HttpServerState> &server, int64_t id) {
    auto connection = std::make_shared<HttpConnection>();
    connection->server = server;
    connection->parser.setLimits(server->limits);
    connection->id = id;
    std::shared_ptr<void> context;
    {
        std::lock_guard<std::mutex> lock(httpTable().lock);
        context = server->tlsContext;
    }
    if (context) { // nothing has been read yet
        std::shared_ptr<Transport> transport = tlsServerTransport(context.get());
        if (!transport) {
            netCloseConnection(id);
            return false;
        }
        netSetTransport(id, std::move(transport));
    }
    if (!netAttach(id, connection))
        return true; // closed already: its reader finds nothing
    bool closed;
    {
        std::lock_guard<std::mutex> lock(httpTable().lock);
        ++server->openConnections;
        closed = server->closed;
        if (!closed)
            server->reading.insert(id);
    }
    if (closed)
        netCloseConnection(id);
    return !closed;
}

// `settings`: body bytes, header bytes, request and idle milliseconds, connections, streaming;
// -1 leaves the default.
void applySettings(HttpServerState &server, const std::vector<int64_t> &settings) {
    auto value = [&](size_t at, int64_t standard) {
        return at < settings.size() && settings[at] >= 0 ? settings[at] : standard;
    };
    server.limits.bodyBytes = value(0, server.limits.bodyBytes);
    server.limits.headerBytes = value(1, server.limits.headerBytes);
    server.times.requestMillis = value(2, server.times.requestMillis);
    server.times.idleMillis = value(3, server.times.idleMillis);
    server.connectionLimit = value(4, server.connectionLimit);
    server.streamBodies = value(5, 0) != 0;
}

} // namespace

int64_t httpOpen(const std::string &address, int port, const std::vector<int64_t> &settings,
                 std::string &why) {
    int64_t listener = netListen(address, port, why);
    if (listener < 0)
        return -1;
    auto server = std::make_shared<HttpServerState>();
    server->listener = listener;
    server->port = netLocalPort(listener);
    server->times = {config::kHttpRequestMillis, config::kHttpIdleMillis, config::kHttpReplyMillis,
                     config::kHttpLingerMillis};
    server->connectionLimit = config::kHttpConnectionLimit;
    applySettings(*server, settings);
    applyTestSettings(*server);
    std::lock_guard<std::mutex> lock(httpTable().lock);
    int64_t id = ++httpTable().lastServer;
    httpTable().servers[id] = server;
    return id;
}

int httpPort(int64_t id) {
    std::lock_guard<std::mutex> lock(httpTable().lock);
    auto server = httpTable().server(id);
    return server ? server->port : 0;
}

bool httpServeTls(int64_t id, void *context) {
    if (!tlsBind())
        return false;
    std::lock_guard<std::mutex> lock(httpTable().lock);
    auto server = httpTable().server(id);
    if (!server)
        return false;
    server->tlsContext = tlsServerContext(context);
    return true;
}

HttpReplaced httpReplaceTls(int64_t id, void *context) {
    std::shared_ptr<void> old; // freed after the lock
    std::lock_guard<std::mutex> lock(httpTable().lock);
    auto server = httpTable().server(id);
    if (!server || server->closed)
        return HttpReplaced::Closed;
    if (!server->tlsContext)
        return HttpReplaced::Plain;
    old = std::move(server->tlsContext);
    // mutation 1385: the old certificate stays in use
    server->tlsContext = compilerMutation() == 1385 ? old : tlsServerContext(context);
    return HttpReplaced::Done;
}

int64_t httpNextConnection(int64_t id) {
    std::shared_ptr<HttpServerState> server;
    {
        std::lock_guard<std::mutex> lock(httpTable().lock);
        server = httpTable().server(id);
    }
    while (server && awaitRoom(server)) {
        std::string why;
        int64_t connection = netAccept(server->listener, why);
        if (connection == 0)
            break;
        if (connection < 0)
            rt_sleep(100); // an error of the listener must not end the server, nor spin
        else if (adopt(server, connection))
            return connection;
    }
    return 0;
}

int64_t httpAccept(int64_t id) {
    for (;;) {
        {
            std::lock_guard<std::mutex> lock(httpTable().lock);
            auto server = httpTable().server(id);
            if (!server)
                return 0;
            if (!server->ready.empty()) {
                int64_t exchange = server->ready.front();
                server->ready.pop_front();
                return exchange;
            }
            server->accepting.push_back(currentRef());
        }
        rt_park();
    }
}

void httpClose(int64_t id) {
    std::vector<int64_t> connections;
    std::vector<ThreadRef> waiting;
    int64_t listener;
    {
        std::lock_guard<std::mutex> lock(httpTable().lock);
        auto server = httpTable().server(id);
        if (!server)
            return;
        server->closed = true;
        listener = server->listener;
        // mutation 851: `close` leaves connections that wait for a request
        if (compilerMutation() != 851)
            connections.assign(server->reading.begin(), server->reading.end());
        for (int64_t exchange : server->ready) { // nobody will answer these
            auto found = httpTable().exchanges.find(exchange);
            if (found == httpTable().exchanges.end())
                continue;
            connections.push_back(found->second.connection);
            cancelScheduled(found->second.timer);
            httpTable().exchanges.erase(found);
        }
        server->ready.clear();
        // mutation 852: a waiting `accept` is not told
        if (compilerMutation() != 852)
            waiting.swap(server->accepting);
        httpTable().servers.erase(id);
    }
    resourceForget(httpClose, id);
    netCloseListener(listener);
    for (int64_t connection : connections)
        netCloseConnection(connection);
    for (ThreadRef thread : waiting)
        unparkThread(thread);
}

} // namespace saqut::rt
