// The idle connections of http_client_pool.h. The lock is never held over a `net` call.
#include "runtime/http_client_pool.h"

#include "runtime/config.h"
#include "runtime/net.h"
#include "runtime/scheduler.h"
#include "runtime/watcher.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace saqut::rt {

namespace {

struct Idle {
    int64_t connection;
    uint64_t timer;
};

struct Pool {
    std::mutex lock;
    std::unordered_map<std::string, std::vector<Idle>> hosts;
};

Pool &pool() { // never destroyed, like the table of `net`
    static Pool *instance = new Pool();
    return *instance;
}

// SAQUT_HTTP_TEST_TIMES=request,idle,...: the tests may only shorten the idle time.
int idleMillis() {
    int request = 0, idle = 0;
    if (const char *text = std::getenv("SAQUT_HTTP_TEST_TIMES"))
        std::sscanf(text, "%d,%d", &request, &idle);
    return idle > 0 ? std::min(idle, config::kHttpIdleMillis) : config::kHttpIdleMillis;
}

// The watcher's thread: nobody used the connection in time.
void expire(int64_t connection) {
    bool found = false;
    {
        std::lock_guard<std::mutex> lock(pool().lock);
        for (auto &[key, list] : pool().hosts)
            for (auto it = list.begin(); it != list.end() && !found; ++it)
                if (it->connection == connection) {
                    list.erase(it);
                    found = true;
                    break;
                }
    }
    if (found)
        netCloseConnection(connection);
}

} // namespace

int64_t httpPoolTake(const std::string &key) {
    for (;;) {
        int64_t connection;
        {
            std::lock_guard<std::mutex> lock(pool().lock);
            auto found = pool().hosts.find(key);
            if (found == pool().hosts.end() || found->second.empty())
                return 0;
            connection = found->second.back().connection;
            cancelScheduled(found->second.back().timer);
            found->second.pop_back();
        }
        // mutation 989: a connection the server has closed is used again
        if (netIsQuiet(connection) || compilerMutation() == 989)
            return connection;
        netCloseConnection(connection);
    }
}

void httpPoolPut(const std::string &key, int64_t connection) {
    int64_t dropped = 0;
    {
        std::lock_guard<std::mutex> lock(pool().lock);
        auto &list = pool().hosts[key];
        list.push_back({connection, scheduleAt(nowNanos() + idleMillis() * 1000000ll, expire,
                                               connection)});
        if (list.size() > static_cast<size_t>(config::kHttpIdlePerHost)) {
            dropped = list.front().connection;
            cancelScheduled(list.front().timer);
            list.erase(list.begin());
        }
    }
    if (dropped)
        netCloseConnection(dropped);
}

void httpPoolClear() {
    std::unordered_map<std::string, std::vector<Idle>> hosts;
    {
        std::lock_guard<std::mutex> lock(pool().lock);
        hosts.swap(pool().hosts);
    }
    for (auto &[key, list] : hosts)
        for (const Idle &idle : list) {
            cancelScheduled(idle.timer);
            netCloseConnection(idle.connection);
        }
}

} // namespace saqut::rt
