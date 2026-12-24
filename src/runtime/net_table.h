// The table of net.h. Its lock only finds records; a record is counted and has a lock of its own,
// under which "is it open, try without blocking, register with the watcher" happens in one piece.
// `close` takes the same lock, so no thread can reach a descriptor number that was given away. No
// thread parks while it holds either lock. Order: record, then watcher, then scheduler.
#pragma once

#include "runtime/isolate.h"
#include "runtime/net_transport.h"

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace saqut::rt {

enum class NetKind : uint8_t { Listener, Connection };

struct NetRecord {
    std::mutex lock;
    NetKind kind = NetKind::Connection;
    int descriptor = -1; // -1: closed
    const Transport *transport = nullptr;
    int localPort = 0, remotePort = 0; // set before the record is in the table
    std::string remoteAddress;         // likewise
    int timeoutMillis = 0;             // 0: none; below 0: refused by `read` and `write`
    bool writingFinished = false;
    // Whose `write` is under way (null: nobody's), and who waits for it to end.
    ThreadRef writer{nullptr, 0};
    std::vector<ThreadRef> writersWaiting;
};

// Takes over the descriptor of `record`; the id.
int64_t netAdd(const std::shared_ptr<NetRecord> &record);
// Null: there is none (any more) of this kind.
std::shared_ptr<NetRecord> netFind(int64_t id, NetKind kind);
// Wakes everybody who waits on it and closes it; nothing happens the second time.
void netRemove(int64_t id, NetKind kind);
// Under the record's lock: the threads that wait for the write turn look again.
void netWakeWriters(NetRecord &record);

} // namespace saqut::rt
