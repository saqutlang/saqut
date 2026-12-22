// The runtime object behind `channel<T>` (docs/ADR.md ADR-9/6), used by channel.cpp. It is in a
// header so that the debugger, which reads it from another process, takes the offsets with
// `offsetof` (src/debugger/Values.cpp).
#pragma once

#include "runtime/handle.h"
#include "runtime/isolate.h"

#include <deque>
#include <mutex>
#include <vector>

namespace saqut::rt {

struct Channel : Handle {
    std::mutex lock;
    std::deque<int64_t> items;      // the oldest first
    std::vector<ThreadRef> waiting; // receivers, and rendezvous senders waiting to be taken
    std::deque<ThreadRef> blocked;  // senders waiting for room, the oldest first
    int64_t capacity = 0;
    int64_t queued = 0;   // senders ever put into `blocked`
    int64_t released = 0; // senders ever woken from it, in the same order
    int64_t sent = 0;
    int64_t taken = 0;
    bool closed = false;
    bool references = false;
};

} // namespace saqut::rt
