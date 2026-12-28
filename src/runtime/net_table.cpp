// The table of connections and listeners (net_table.h).
#include "runtime/net_table.h"

#include "runtime/net.h"
#include "runtime/resources.h"
#include "runtime/watcher.h"
#include "support/CompilerMutation.h"

#include <cerrno>
#include <cstdio>
#include <sys/socket.h>
#include <unordered_map>

namespace saqut::rt {

namespace {

struct NetTable {
    std::mutex lock;
    std::unordered_map<int64_t, std::shared_ptr<NetRecord>> records;
    int64_t last = 0;
};
NetTable &table() { // never destroyed: other threads may still use it while the program ends
    static NetTable *instance = new NetTable();
    return *instance;
}

std::string counted(int64_t count, const char *what) {
    return std::to_string(count) + " " + what + (count == 1 ? "" : "s");
}

} // namespace

int64_t netAdd(const std::shared_ptr<NetRecord> &record) {
    std::lock_guard<std::mutex> lock(table().lock);
    int64_t id = ++table().last;
    if (compilerMutation() == 803) // mutation 803: a freed number is used again
        for (id = 1; table().records.count(id) != 0;)
            ++id;
    table().records[id] = record;
    return id;
}

std::shared_ptr<NetRecord> netFind(int64_t id, NetKind kind) {
    std::lock_guard<std::mutex> lock(table().lock);
    auto found = table().records.find(id);
    if (found == table().records.end())
        return nullptr;
    // mutation 823: a listener's number works as a connection
    if (found->second->kind != kind && compilerMutation() != 823)
        return nullptr;
    return found->second;
}

bool netAttach(int64_t connection, const std::shared_ptr<NetAttachment> &attachment) {
    std::shared_ptr<NetRecord> record = netFind(connection, NetKind::Connection);
    if (!record)
        return false;
    std::lock_guard<std::mutex> lock(record->lock);
    if (record->descriptor < 0)
        return false;
    record->attachment = attachment;
    return true;
}

void netSetTransport(int64_t connection, std::shared_ptr<Transport> transport) {
    if (auto record = netFind(connection, NetKind::Connection)) {
        std::lock_guard<std::mutex> lock(record->lock);
        record->transport = std::move(transport);
    }
}

void netSpoil(int64_t connection) {
    if (auto record = netFind(connection, NetKind::Connection)) {
        std::lock_guard<std::mutex> lock(record->lock);
        if (record->descriptor >= 0 && record->transport)
            record->transport->spoil();
    }
}

bool netIsQuiet(int64_t connection) {
    std::shared_ptr<NetRecord> record = netFind(connection, NetKind::Connection);
    if (!record)
        return false;
    std::lock_guard<std::mutex> lock(record->lock);
    char byte;
    return record->descriptor >= 0 &&
           recv(record->descriptor, &byte, 1, MSG_PEEK | MSG_DONTWAIT) < 0 &&
           (errno == EAGAIN || errno == EWOULDBLOCK);
}

std::shared_ptr<NetAttachment> netAttachment(int64_t connection) {
    std::shared_ptr<NetRecord> record = netFind(connection, NetKind::Connection);
    if (!record)
        return nullptr;
    std::lock_guard<std::mutex> lock(record->lock);
    return record->attachment;
}

void netWakeWriters(NetRecord &record) {
    for (ThreadRef waiter : record.writersWaiting)
        unparkThread(waiter);
    record.writersWaiting.clear();
}

std::shared_ptr<NetAttachment> netDetach(int64_t connection) {
    std::shared_ptr<NetRecord> record = netFind(connection, NetKind::Connection);
    if (!record)
        return nullptr;
    std::lock_guard<std::mutex> lock(record->lock);
    std::shared_ptr<NetAttachment> attachment = std::move(record->attachment);
    record->attachment = nullptr;
    return attachment;
}

void netRemove(int64_t id, NetKind kind) {
    std::shared_ptr<NetRecord> record = netFind(id, kind);
    if (!record)
        return;
    std::shared_ptr<NetAttachment> attachment;
    {
        std::lock_guard<std::mutex> lock(record->lock);
        if (record->descriptor >= 0) {
            attachment = record->attachment;
            if (record->transport)
                record->transport->close(record->descriptor);
            // mutation 804: the descriptor stays open
            if (compilerMutation() != 804)
                closeDescriptor(record->descriptor);
            else
                wakeWaiters(record->descriptor);
            record->descriptor = -1;
            netWakeWriters(*record);
        }
    }
    resourceForget(kind == NetKind::Connection ? netCloseConnection : netCloseListener, id);
    if (attachment)
        attachment->closed();
    std::lock_guard<std::mutex> lock(table().lock);
    table().records.erase(id);
}

void netCloseConnection(int64_t connection) { netRemove(connection, NetKind::Connection); }
void netCloseListener(int64_t listener) { netRemove(listener, NetKind::Listener); }

void netSetTimeout(int64_t connection, int milliseconds) {
    if (auto record = netFind(connection, NetKind::Connection)) {
        std::lock_guard<std::mutex> lock(record->lock);
        record->timeoutMillis = milliseconds;
    }
}

int netLocalPort(int64_t listener) {
    auto record = netFind(listener, NetKind::Listener);
    return record ? record->localPort : 0;
}

std::string netRemoteAddress(int64_t connection) {
    auto record = netFind(connection, NetKind::Connection);
    return record ? record->remoteAddress : std::string();
}

int netRemotePort(int64_t connection) {
    auto record = netFind(connection, NetKind::Connection);
    return record ? record->remotePort : 0;
}

int64_t netOpenCount() {
    std::lock_guard<std::mutex> lock(table().lock);
    return static_cast<int64_t>(table().records.size());
}

void netReportUnclosed() {
    int64_t connections = 0, listeners = 0;
    {
        std::lock_guard<std::mutex> lock(table().lock);
        for (const auto &[id, record] : table().records)
            ++(record->kind == NetKind::Connection ? connections : listeners);
    }
    // mutation 819: nothing is said about what was left open
    if (connections + listeners == 0 || compilerMutation() == 819)
        return;
    std::string what = connections ? counted(connections, "connection") : "";
    if (listeners)
        what += (what.empty() ? "" : " and ") + counted(listeners, "listener");
    std::fprintf(stderr, "%s %s not closed\n", what.c_str(),
                 connections + listeners == 1 ? "was" : "were");
}

} // namespace saqut::rt
