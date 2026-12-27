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

#ifdef SAQUT_LAB
namespace lab {
struct Object;
}
#endif

// Where the values of a channel come from when no thread sends them (the output of a child
// process, signals): a `receive` from the empty channel asks for one, so nothing is read ahead
// and no thread has to run for it.
struct ChannelSource {
    virtual ~ChannelSource() = default;
    // Parks until there is a value, which the caller owns; false: there will be no more.
    virtual bool pull(int64_t &value) = 0;
    virtual void stop() = 0; // the channel was closed: the parked `pull`s return false
};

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
    ChannelSource *source = nullptr; // set before the channel is used, never changed
#ifdef SAQUT_LAB // last, so that the offsets the debugger reads stay
    lab::Object *lab = nullptr;
#endif
};

} // namespace saqut::rt
