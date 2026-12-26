// Collecting the waits (runtime/lab/Waits.h).
#include "runtime/lab/Waits.h"

#include "support/CompilerMutation.h"

#include <algorithm>

namespace saqut::rt::lab {

const char *waitKindName(WaitKind kind) {
    constexpr const char *kNames[kWaitKinds] = {
        "channel send", "channel receive",     "mutex", "sleep",
        "join",         "wait for threads",    "yield", "preempted",
        "network",      "files and processes", "other"};
    return kNames[static_cast<size_t>(kind)];
}

WaitKind waitKindOf(const std::string &operation) {
    auto starts = [&](const char *with) { return operation.rfind(with, 0) == 0; };
    if (operation == "channel.send")
        return WaitKind::ChannelSend;
    if (operation == "channel.receive")
        return WaitKind::ChannelReceive;
    if (operation == "mutex.lock")
        return WaitKind::Mutex;
    if (operation == "sleep")
        return WaitKind::Sleep;
    if (operation == "join")
        return WaitKind::Join;
    if (operation == "wait for threads")
        return WaitKind::AllThreads;
    if (operation == "yield")
        return WaitKind::Yield;
    if (starts("net.") || starts("http."))
        return WaitKind::Network;
    if (starts("fs.") || starts("stdin.") || starts("process.") || starts("test."))
        return WaitKind::Blocking;
    return WaitKind::Other;
}

void WaitTimes::add(Site site, uint64_t duration) {
    ++times;
    ticks += duration;
    for (SiteTimes &known : sites)
        if (known.site == site) {
            ++known.times;
            known.ticks += duration;
            return;
        }
    if (sites.size() < kMostSites)
        sites.push_back({site, 1, duration});
}

Object *Waits::newObject(bool channel, Site created, int64_t capacity) {
    if (objects_.size() >= kMostObjects) {
        Object &rest = others_[channel ? 0 : 1];
        rest.channel = channel;
        return &rest;
    }
    Object &object = objects_.emplace_back();
    object.channel = channel;
    object.number = objects_.size();
    object.created = created;
    object.capacity = capacity;
    return &object;
}

void Waits::addToSecond(uint64_t second, uint64_t duration, uint64_t ended) {
    Second &slot = seconds_[second % kSeconds];
    if (slot.second != second)
        slot = {second, 0, 0};
    slot.ticks += duration;
    slot.waits += ended;
    if (slot.ticks > busiest_.ticks || slot.second == busiest_.second)
        busiest_ = slot;
}

void Waits::record(const Wait &wait, uint64_t second, double perSecond) {
    kinds_[static_cast<size_t>(wait.kind)].add(wait.site, wait.duration);
    if (Object *object = wait.object) {
        bool receiving = wait.kind == WaitKind::ChannelReceive;
        // mutation 1143: who waits to send and who waits to receive are mixed up
        if (compilerMutation() == 1143)
            receiving = !receiving;
        (receiving ? object->receivers : object->senders).add(wait.site, wait.duration);
    }
    // a wait is spread over the seconds it covers
    uint64_t left = wait.duration;
    double step = perSecond > 0 ? perSecond : 1;
    for (uint64_t at = second, ended = 1, n = 0; left && n < kSeconds; --at, ended = 0, ++n) {
        uint64_t part = std::min<uint64_t>(left, static_cast<uint64_t>(step));
        addToSecond(at, part, ended);
        left -= part;
        if (at == 0)
            break;
    }
    // mutation 1144: short waits are listed as well
    if (wait.duration < leastListed && compilerMutation() != 1144)
        return;
    auto shorter = [](const Listed &a, const Listed &b) {
        return a.wait.duration > b.wait.duration; // a heap with the shortest first
    };
    if (longest_.size() == kMostLongest) {
        if (wait.duration <= longest_.front().wait.duration)
            return;
        std::pop_heap(longest_.begin(), longest_.end(), shorter);
        longest_.pop_back();
    }
    longest_.push_back({wait, *wait.thread});
    std::push_heap(longest_.begin(), longest_.end(), shorter);
}

void Waits::held(Object &mutex, Site site, uint64_t duration) {
    if (duration > mutex.longestHeld) {
        mutex.longestHeld = duration;
        mutex.longestHolder = site;
    }
}

} // namespace saqut::rt::lab
