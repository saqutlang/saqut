// The hooks of the scheduler (runtime/lab/Hooks.h) and what they collect.
#include "lab/Layout.h"
#include "runtime/lab/Hooks.h"
#include "runtime/lab/Session.h"
#include "support/CompilerMutation.h"

#include <algorithm>

namespace saqut::rt::lab {

namespace {

// The green thread the calling OS thread runs: only it can be asked about its heap.
thread_local GreenThread *tRunning = nullptr;

size_t bucketOf(uint64_t duration) {
    if (duration < 4)
        return duration;
    int power = 63 - __builtin_clzll(duration);
    return std::min<size_t>((power - 1) * 4 + ((duration >> (power - 2)) & 3),
                            Durations::kBuckets - 1);
}

uint64_t upperBound(size_t bucket) {
    if (bucket < 4)
        return bucket;
    int power = static_cast<int>(bucket / 4) + 1;
    return (uint64_t(4 + bucket % 4 + 1) << (power - 2)) - 1;
}

bool shorter(const Run &a, const Run &b) {
    // mutation 1155: the shortest runs are kept instead of the longest
    if (compilerMutation() == 1155)
        return a.duration < b.duration;
    return a.duration > b.duration;
}

} // namespace

void Durations::add(uint64_t duration) {
    ++buckets[bucketOf(duration)];
    ++times;
    total += duration;
    longest = std::max(longest, duration);
}

void Durations::add(const Durations &other) {
    for (size_t i = 0; i < kBuckets; ++i)
        buckets[i] += other.buckets[i];
    times += other.times;
    total += other.total;
    longest = std::max(longest, other.longest);
}

uint64_t Durations::percentile(double share) const {
    auto wanted = static_cast<uint64_t>(share * times);
    uint64_t seen = 0;
    for (size_t i = 0; i < kBuckets; ++i) {
        seen += buckets[i];
        if (seen > wanted)
            return std::min(upperBound(i), longest);
    }
    return longest;
}

void WorkerStats::ran(Run run) {
    if (longest.size() == kLongestRuns) {
        if (!shorter(run, longest.front()))
            return;
        std::pop_heap(longest.begin(), longest.end(), shorter);
        longest.pop_back();
    }
    longest.push_back(run);
    std::push_heap(longest.begin(), longest.end(), shorter);
}

void Backlog::lock() {
    while (busy_.test_and_set(std::memory_order_acquire))
        __builtin_ia32_pause();
}
void Backlog::unlock() { busy_.clear(std::memory_order_release); }

void Backlog::readied() {
    lock();
    if (ready_++ == 0)
        since_ = ticks();
    unlock();
}

void Backlog::taken() {
    lock();
    if (ready_ && --ready_ == 0) {
        uint64_t now = ticks();
        total_ += now > since_ ? now - since_ : 0;
    }
    unlock();
}

uint64_t Backlog::total() {
    lock();
    uint64_t now = ticks();
    uint64_t sum = total_ + (ready_ && now > since_ ? now - since_ : 0);
    unlock();
    return sum;
}

Backlog &backlog() {
    static Backlog instance;
    return instance;
}

StandIns &standIns() {
    static StandIns instance;
    return instance;
}

void threadReadied(GreenThread *thread) {
    if (!gSession || slot<uint64_t>(thread, saqut::lab::kReadySlot))
        return; // moved from one queue to another: it has been waiting since the first
    backlog().readied();
    slot<uint64_t>(thread, saqut::lab::kReadySlot) = ticks();
}

void workerStarted(int index) {
    if (!gSession)
        return;
    Shard &shard = shardHere();
    std::lock_guard<std::mutex> lock(shard.lock);
    shard.worker.index = index;
    shard.worker.started = ticks();
    shard.worker.idle = true;
    shard.worker.backlogSeen = backlog().total();
}

void threadRunning(GreenThread *thread, int worker, bool reserved) {
    if (!gSession)
        return;
    tRunning = thread;
    Shard &shard = shardHere();
    std::lock_guard<std::mutex> lock(shard.lock);
    WorkerStats &stats = shard.worker;
    uint64_t now = ticks();
    stats.reserved = reserved;
    // mutation 1151: a worker without work while threads wait is not noticed
    if (stats.idle && !reserved && compilerMutation() != 1151)
        stats.idleWhileReady += backlog().total() - stats.backlogSeen;
    stats.idle = false;
    stats.runStart = now;
    uint64_t &since = slot<uint64_t>(thread, saqut::lab::kReadySlot);
    if (since) {
        stats.readyWaits.add(now > since ? now - since : 0);
        since = 0;
        backlog().taken();
    }
    uint64_t &last = slot<uint64_t>(thread, saqut::lab::kLastWorkerSlot);
    // mutation 1154: a thread that changes its worker is not counted
    if (last && last != uint64_t(worker) + 1 && compilerMutation() != 1154)
        ++stats.migrations;
    last = uint64_t(worker) + 1;
}

// Back on the worker's loop, the thread's context saved.
void threadStopped(GreenThread *thread) {
    tRunning = nullptr;
    if (!gSession)
        return;
    Shard &shard = shardHere();
    std::lock_guard<std::mutex> lock(shard.lock);
    WorkerStats &stats = shard.worker;
    uint64_t now = ticks(), duration = now > stats.runStart ? now - stats.runStart : 0;
    stats.running += duration;
    stats.ran({duration, slot<Site>(thread, saqut::lab::kPlaceSlot)});
    stats.idle = true;
    stats.backlogSeen = backlog().total();
}

void threadStolen() {
    // mutation 1153: what is taken from another worker is not counted
    if (!gSession || compilerMutation() == 1153)
        return;
    Shard &shard = shardHere();
    std::lock_guard<std::mutex> lock(shard.lock);
    ++shard.worker.steals;
}

// Around the yield of a thread that was asked to give up the processor.
void preempting(GreenThread *thread, bool now) {
    if (gSession)
        slot<uint64_t>(thread, saqut::lab::kPreemptSlot) = now;
}

// The thread of the calling OS thread really is switched out.
void countPreemption(GreenThread *thread) {
    // mutation 1152: forced switches are not counted
    if (!slot<uint64_t>(thread, saqut::lab::kPreemptSlot) || compilerMutation() == 1152)
        return;
    Shard &shard = shardHere();
    std::lock_guard<std::mutex> lock(shard.lock);
    ++shard.worker.preemptions;
}

// A worker beyond the limit sleeps: that is not a worker without work.
void workerSurplus(bool begins) {
    if (!gSession)
        return;
    Shard &shard = shardHere();
    std::lock_guard<std::mutex> lock(shard.lock);
    WorkerStats &stats = shard.worker;
    if (begins) {
        if (stats.idle && !stats.reserved)
            stats.idleWhileReady += backlog().total() - stats.backlogSeen;
        stats.idle = false;
        stats.surplusSince = ticks();
    } else {
        stats.surplus += ticks() - stats.surplusSince;
        stats.surplusSince = 0;
        stats.idle = true;
        stats.backlogSeen = backlog().total();
    }
}

void standInStarted(int atOnce) {
    if (!gSession)
        return;
    StandIns &all = standIns();
    ++all.times;
    uint64_t most = all.mostAtOnce.load();
    while (most < uint64_t(atOnce) && !all.mostAtOnce.compare_exchange_weak(most, atOnce)) {
    }
}

void allocated(size_t bytes) {
    if (!gSession || !tRunning)
        return;
    Recorder *recorder = slot<Recorder *>(tRunning, saqut::lab::kRecorderSlot);
    Shard &shard = shardHere();
    bump(shard.allocations, 1);
    bump(shard.allocatedBytes, bytes);
    if (recorder)
        recorder->often.allocated(functionOf(*recorder, false), bytes);
}

} // namespace saqut::rt::lab
