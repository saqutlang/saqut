// The hooks of channels and mutexes (runtime/lab/Hooks.h).
#include "lab/Layout.h"
#include "runtime/channel.h"
#include "runtime/lab/Hooks.h"
#include "runtime/lab/Session.h"
#include "runtime/mutex.h"
#include "support/CompilerMutation.h"

namespace saqut::rt::lab {

namespace {

Recorder *recorderHere() { return slot<Recorder *>(currentThread(), saqut::lab::kRecorderSlot); }

Object *newObject(bool channel, int64_t capacity) {
    Recorder *recorder = recorderHere();
    Site created = recorder ? placeOf(*gSession, *recorder) : nullptr;
    std::lock_guard<std::mutex> lock(gSession->lock);
    return gSession->program.waits.newObject(channel, created, capacity);
}

// The running operation works on `object`.
void operatesOn(Object *object, bool receiving = false) {
    if (Recorder *recorder = recorderHere()) {
        recorder->object = object;
        recorder->receiving = receiving;
    }
}

void atLeast(std::atomic<uint64_t> &most, uint64_t value) {
    uint64_t seen = most.load(std::memory_order_relaxed);
    while (seen < value && !most.compare_exchange_weak(seen, value, std::memory_order_relaxed)) {
    }
}

} // namespace

void channelCreated(Channel &channel) {
    if (gSession)
        channel.lab = newObject(true, channel.capacity);
}

void channelSending(Channel &channel) {
    if (!channel.lab)
        return;
    channel.lab->sends.fetch_add(1, std::memory_order_relaxed);
    operatesOn(channel.lab);
}

void channelSent(Channel &channel) {
    // mutation 1149: how full a channel got is not kept
    if (channel.lab && compilerMutation() != 1149)
        atLeast(channel.lab->mostHeld, channel.items.size());
}

void channelReceiving(Channel &channel) {
    if (!channel.lab)
        return;
    channel.lab->receives.fetch_add(1, std::memory_order_relaxed);
    if (channel.source)
        channel.lab->fed.store(true, std::memory_order_relaxed);
    operatesOn(channel.lab, true);
}

void channelReceived(Channel &channel) {
    if (channel.lab)
        channel.lab->values.fetch_add(1, std::memory_order_relaxed);
}

void mutexCreated(Mutex &mutex) {
    if (gSession)
        mutex.lab = newObject(false, 0);
}

void mutexLocking(Mutex &mutex) {
    if (mutex.lab)
        operatesOn(mutex.lab);
}

void mutexLocked(Mutex &mutex) {
    Recorder *recorder = recorderHere();
    if (!mutex.lab || !recorder)
        return;
    mutex.lab->locks.fetch_add(1, std::memory_order_relaxed);
    recorder->held.push_back({mutex.lab, ticks(), recorder->site});
}

// Also how a mutex gets its first value: then nothing is held.
void mutexUnlocking(Mutex &mutex) {
    Recorder *recorder = recorderHere();
    if (!mutex.lab || !recorder)
        return;
    for (size_t i = recorder->held.size(); i-- > 0;) {
        if (recorder->held[i].mutex != mutex.lab)
            continue;
        uint64_t duration = ticks() - recorder->held[i].since;
        Shard &shard = shardHere();
        std::lock_guard<std::mutex> lock(shard.lock);
        shard.waits.objects[mutex.lab].held(recorder->held[i].site, duration);
        recorder->held.erase(recorder->held.begin() + i);
        return;
    }
}

} // namespace saqut::rt::lab
