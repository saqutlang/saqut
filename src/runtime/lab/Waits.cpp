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

void WaitTimes::add(const WaitTimes &other) {
    times += other.times;
    ticks += other.ticks;
    for (const SiteTimes &theirs : other.sites) {
        auto known = std::find_if(sites.begin(), sites.end(),
                                  [&](const SiteTimes &mine) { return mine.site == theirs.site; });
        if (known != sites.end()) {
            known->times += theirs.times;
            known->ticks += theirs.ticks;
        } else if (sites.size() < kMostSites) {
            sites.push_back(theirs);
        }
    }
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
    if (channel)
        object.seconds = std::make_unique<ChannelSecond[]>(kChannelSeconds);
    return &object;
}

void Waits::addToSecond(const Wait &wait, uint64_t second, uint64_t duration, uint64_t ended) {
    WaitKind kind = wait.kind;
    if (Object *object = wait.object; object && object->seconds) {
        ChannelSecond &at = object->seconds[second % kChannelSeconds];
        uint64_t held = at.second.load();
        if (held != second && at.second.compare_exchange_strong(held, second))
            for (int side = 0; side < 2; ++side) {
                at.waits[side].store(0);
                at.ticks[side].store(0);
            }
        int side = kind == WaitKind::ChannelReceive;
        at.waits[side].fetch_add(ended);
        at.ticks[side].fetch_add(duration);
    }
    Second &slot = seconds_[second % kSeconds];
    uint64_t held = slot.second.load();
    if (held != second && slot.second.compare_exchange_strong(held, second)) {
        slot.ticks.store(0);
        slot.waits.store(0);
        for (size_t i = 0; i < kWaitKinds; ++i) {
            slot.kindTicks[i].store(0);
            slot.kindWaits[i].store(0);
        }
    }
    slot.kindTicks[static_cast<size_t>(kind)].fetch_add(duration);
    slot.kindWaits[static_cast<size_t>(kind)].fetch_add(ended);
    uint64_t ticks = slot.ticks.fetch_add(duration) + duration;
    uint64_t waits = slot.waits.fetch_add(ended) + ended;
    if (ticks > busiestTicks_.load() || second == busiestSecond_.load()) {
        busiestSecond_.store(second);
        busiestTicks_.store(ticks);
        busiestWaits_.store(waits);
    }
}

void Waits::count(const Wait &wait, uint64_t second, double perSecond) {
    uint64_t duration = wait.duration;
    // a wait is spread over the seconds it covers
    uint64_t left = duration;
    double step = perSecond > 0 ? perSecond : 1;
    for (uint64_t at = second, ended = 1, n = 0; left && n < kSeconds; --at, ended = 0, ++n) {
        uint64_t part = std::min<uint64_t>(left, static_cast<uint64_t>(step));
        addToSecond(wait, at, part, ended);
        left -= part;
        if (at == 0)
            break;
    }
}

void Waits::window(uint64_t first, uint64_t last, uint64_t (&times)[kWaitKinds],
                   uint64_t (&ticks)[kWaitKinds]) const {
    for (const Second &slot : seconds_) {
        uint64_t second = slot.second.load();
        // mutation 1164: a window holds its last second only
        if (second > last || second < (compilerMutation() == 1164 ? last : first))
            continue;
        for (size_t i = 0; i < kWaitKinds; ++i) {
            times[i] += slot.kindWaits[i].load();
            ticks[i] += slot.kindTicks[i].load();
        }
    }
}

void WaitShard::record(const Wait &wait, uint64_t leastListed) {
    kinds[static_cast<size_t>(wait.kind)].add(wait.site, wait.duration);
    if (wait.object) {
        bool receiving = wait.kind == WaitKind::ChannelReceive;
        // mutation 1143: who waits to send and who waits to receive are mixed up
        if (compilerMutation() == 1143)
            receiving = !receiving;
        ObjectWaits &at = objects[wait.object];
        (receiving ? at.receivers : at.senders).add(wait.site, wait.duration);
    }
    // mutation 1144: short waits are listed as well
    if (wait.duration >= leastListed || compilerMutation() == 1144)
        list({wait, *wait.thread});
}

void WaitShard::list(const ListedWait &wait) {
    auto shorter = [](const ListedWait &a, const ListedWait &b) {
        return a.wait.duration > b.wait.duration;
    };
    if (longest.size() == kMostLongest) {
        if (wait.wait.duration <= longest.front().wait.duration)
            return;
        std::pop_heap(longest.begin(), longest.end(), shorter);
        longest.pop_back();
    }
    longest.push_back(wait);
    std::push_heap(longest.begin(), longest.end(), shorter);
}

void Waits::absorb(const WaitShard &shard) {
    for (size_t i = 0; i < kWaitKinds; ++i)
        all_.kinds[i].add(shard.kinds[i]);
    for (const auto &[object, waits] : shard.objects) {
        object->waited.senders.add(waits.senders);
        object->waited.receivers.add(waits.receivers);
        object->waited.held(waits.longestHolder, waits.longestHeld);
    }
    for (const ListedWait &wait : shard.longest)
        all_.list(wait);
}

void ObjectWaits::held(Site site, uint64_t duration) {
    if (duration > longestHeld) {
        longestHeld = duration;
        longestHolder = site;
    }
}

} // namespace saqut::rt::lab
