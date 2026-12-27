// `channel<T>` (DECISIONS.md K-120, K-121): a typed queue between green threads. `capacity` values
// fit, a `send` into a full channel parks the sender, a `receive` from an empty one parks the
// receiver. Capacity 0 is a rendezvous: `send` returns when the value was taken. `close`
// (K-121/12): `send` returns false, also for a sender that is parked right then; buffered values
// are still received, then `receive` gives nothing; a second `close` does nothing. A value is a 64
// bit slot; `references` says whether it is a heap reference, which the channel then owns.
//
// Parking: a thread registers in a wait list under the channel's lock, unlocks and only then parks.
// An unpark that arrives in between leaves a token and the park returns at once, so no wakeup is
// lost; every waiter looks at its condition again in a loop.
#include "runtime/channel.h"
#include "runtime/RuntimeFunctions.h"
#include "runtime/defer.h"
#include "runtime/handle.h"
#include "runtime/heap.h"
#include "runtime/isolate.h"
#include "runtime/lab/Hooks.h"
#include "runtime/resources.h"
#include "support/CompilerMutation.h"

#include <deque>
#include <mutex>
#include <vector>

namespace saqut::rt {

namespace {

using Lock = std::unique_lock<std::mutex>;

// The handles that came with `value` are the running thread's now.
void claim(const Channel &channel, int64_t value) {
    if (channel.references && resourcesListed())
        resourceClaim(reinterpret_cast<ObjHeader *>(value), currentMemory());
}

void releaseItems(const Channel &channel, const std::deque<int64_t> &items) {
    if (channel.references)
        for (int64_t item : items)
            releaseReference(reinterpret_cast<ObjHeader *>(item));
}

void destroyChannel(Handle *handle) {
    auto *channel = static_cast<Channel *>(handle);
    releaseItems(*channel, channel->items);
    delete channel->source;
    delete channel;
}

// Wakes every green thread that waits on this channel; each one looks at the state again.
void wake(Channel &channel) {
    for (ThreadRef waiter : channel.waiting)
        unparkThread(waiter);
    channel.waiting.clear();
}

void wait(Channel &channel, Lock &guard) {
    channel.waiting.push_back(currentRef());
    guard.unlock();
    parkForPeer();
    guard.lock();
}

// Room for one value: the sender that waited longest. (With 100 000 blocked senders, waking them
// all would make every `receive` cost that much.)
void wakeSender(Channel &channel) {
    while (!channel.blocked.empty()) {
        ++channel.released;
        ThreadRef sender = channel.blocked.front();
        channel.blocked.pop_front();
        if (sender.thread->id.load() == sender.id) { // a dropped callback may still be queued
            unparkThread(sender);
            return;
        }
    }
}

// Waits in the sender queue until a `receive` or `close` picks this thread: a spurious wakeup parks
// again without queueing twice, so one wakeup of the queue always reaches a sender that waits.
void waitForRoom(Channel &channel, Lock &guard) {
    int64_t place = channel.queued++;
    channel.blocked.push_back(currentRef());
    GreenThread *self = currentThread();
    self->blockedOn = &channel;
    self->blockedPlace = place;
    while (channel.released <= place) {
        guard.unlock();
        parkForPeer();
        guard.lock();
    }
    self->blockedOn = nullptr;
}

} // namespace

void channelAbandon(Handle &handle, int64_t place) {
    auto &channel = static_cast<Channel &>(handle);
    Lock guard(channel.lock);
    if (channel.released > place) // it was picked for the room and will never take it
        wakeSender(channel);
}

void drainChannel(Handle &handle) {
    auto &channel = static_cast<Channel &>(handle);
    std::deque<int64_t> items;
    {
        Lock guard(channel.lock);
        items.swap(channel.items);
    }
    releaseItems(channel, items);
}

extern "C" {

using namespace saqut::rt;

int64_t rt_channel_new(int64_t capacity, int64_t references) {
    stackHeadroom();
    auto *channel = new Channel();
    handleBorn(*channel, rt_desc_channel, destroyChannel);
    channel->capacity = capacity;
    channel->references = references != 0;
    SAQUT_LAB_HOOK(channelCreated(*channel));
    return reinterpret_cast<int64_t>(static_cast<Handle *>(channel));
}

// Takes over the caller's reference of `value`; a closed channel releases it and gives false.
bool rt_channel_send(void *handle, int64_t value) {
    stackHeadroom();
    auto &channel = *static_cast<Channel *>(static_cast<Handle *>(handle));
    // before any parking: the value of a sender that dies must already be on its way
    if (channel.references)
        value = reinterpret_cast<int64_t>(crossBoundary(reinterpret_cast<ObjHeader *>(value)));
    if (saqut::compilerMutation() == 233) { // mutation 233: a planted race, for the TSan build
        static int64_t sends;
        ++sends;
    }
    SAQUT_LAB_HOOK(channelSending(channel));
    Lock guard(channel.lock);
    // a channel with a source is not sent to: a parked `receive` would not see it
    if (channel.source != nullptr) {
        guard.unlock();
        claim(channel, value); // the send failed: they never left
        if (channel.references)
            releaseReference(reinterpret_cast<ObjHeader *>(value));
        return false;
    }
    int64_t limit = channel.capacity < 1 ? 1 : channel.capacity;
    while (!channel.closed && static_cast<int64_t>(channel.items.size()) >= limit)
        waitForRoom(channel, guard);
    if (channel.closed) {
        guard.unlock();
        claim(channel, value); // the send failed: they never left
        if (channel.references)
            releaseReference(reinterpret_cast<ObjHeader *>(value));
        return false;
    }
    channel.items.push_back(value);
    int64_t ticket = ++channel.sent;
    SAQUT_LAB_HOOK(channelSent(channel));
    wake(channel);
    if (channel.capacity == 0) { // rendezvous: wait until this value was taken
        while (!channel.closed && channel.taken < ticket)
            wait(channel, guard);
        return channel.taken >= ticket;
    }
    return true;
}

// True: a value was taken, rt_channel_received gives it (with its reference). False: closed and
// drained.
bool rt_channel_receive(void *handle) {
    stackHeadroom();
    auto &channel = *static_cast<Channel *>(static_cast<Handle *>(handle));
    GreenThread *self = currentThread();
    SAQUT_LAB_HOOK(channelReceiving(channel));
    Lock guard(channel.lock);
    while (channel.items.empty()) {
        if (channel.closed) {
            self->received = 0;
            return false;
        }
        if (channel.source == nullptr) {
            wait(channel, guard);
            continue;
        }
        guard.unlock();
        int64_t value = 0;
        bool got = channel.source->pull(value);
        guard.lock();
        if (got) {
            self->received = value;
            SAQUT_LAB_HOOK(channelReceived(channel));
            return true;
        }
        channel.closed = true;
        wake(channel);
    }
    self->received = channel.items.front();
    claim(channel, self->received);
    channel.items.pop_front();
    ++channel.taken;
    SAQUT_LAB_HOOK(channelReceived(channel));
    wake(channel);
    wakeSender(channel);
    return true;
}

int64_t rt_channel_received() { return currentThread()->received; }

// `ch.length`: the values waiting to be received. A sender parked for room has not put its value in
// yet; the value of a parked rendezvous sender is in `items` but above the capacity of 0.
int64_t rt_channel_length(void *handle) {
    stackHeadroom();
    auto &channel = *static_cast<Channel *>(static_cast<Handle *>(handle));
    int mutation = saqut::compilerMutation();
    Lock guard(channel.lock, std::defer_lock);
    if (mutation != 276) // mutation 276: read without the lock, for the TSan build
        guard.lock();
    int64_t waiting = static_cast<int64_t>(channel.items.size());
    if (mutation == 274 && channel.closed) // mutation 274: a closed channel reports nothing
        waiting = 0;
    if (mutation == 272) // mutation 272: not capped at the capacity
        return waiting;
    return waiting < channel.capacity ? waiting : channel.capacity;
}

// Never changes after creation, so it needs no lock.
int64_t rt_channel_capacity(void *handle) {
    if (saqut::compilerMutation() == 273) // mutation 273: gives the length
        return rt_channel_length(handle);
    return static_cast<Channel *>(static_cast<Handle *>(handle))->capacity;
}

void rt_channel_close(void *handle) {
    stackHeadroom();
    auto &channel = *static_cast<Channel *>(static_cast<Handle *>(handle));
    std::deque<int64_t> undelivered;
    {
        Lock guard(channel.lock);
        channel.closed = true;
        if (channel.capacity == 0) // the value of a parked sender is not delivered
            undelivered.swap(channel.items);
        wake(channel);
        while (!channel.blocked.empty())
            wakeSender(channel);
    }
    if (channel.source != nullptr)
        channel.source->stop();
    releaseItems(channel, undelivered);
}

} // extern "C"
} // namespace saqut::rt
