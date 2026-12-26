// The ready threads (docs/ADR.md ADR-9/8): one shared queue, and per worker an own queue plus a
// slot for the thread its running one has just woken. A worker without work takes from the others;
// an idle one watches them for a moment before it sleeps.
#include "runtime/lab/Hooks.h"
#include "runtime/scheduler.h"
#include "support/CompilerMutation.h"

#include <cstdlib>

namespace saqut::rt {

namespace {

constexpr int64_t kSpinNanos = 50000; // without any traffic the spinning worker goes to sleep
constexpr int64_t kStealNanos = 5000; // a thread that waited this long in a slot is taken away

// Test mode (SAQUT_SCHED_SEED=N): the next thread is picked from the run queue at random.
struct Seed {
    uint64_t state = 0;
    bool on = false;
    Seed() {
        if (const char *text = std::getenv("SAQUT_SCHED_SEED")) {
            state = std::strtoull(text, nullptr, 10) * 2654435761u + 88172645463325252ull;
            on = true;
        }
    }
};
Seed &seed() {
    static Seed instance;
    return instance;
}

GreenThread *takeReady(Scheduler &scheduler) {
    if (scheduler.ready.empty())
        return nullptr;
    size_t index = 0;
    if (seed().on && scheduler.ready.size() > 1) {
        uint64_t &state = seed().state;
        state ^= state << 13;
        state ^= state >> 7;
        state ^= state << 17;
        index = (size_t)(state % scheduler.ready.size());
    }
    GreenThread *thread = scheduler.ready[index];
    scheduler.ready.erase(scheduler.ready.begin() + (long)index);
    countReady(scheduler);
    return thread;
}

} // namespace

void countReady(Scheduler &scheduler) {
    scheduler.readyCount.store(scheduler.ready.size(), std::memory_order_relaxed);
}

void queueReady(Scheduler &scheduler, GreenThread *thread) {
    SAQUT_LAB_HOOK(threadReadied(thread));
    // mutation 1092: `main` is queued like any thread and may move to another OS thread
    if (mainReserved(scheduler) && isMainThread(thread) && compilerMutation() != 1092) {
        scheduler.mainReady.store(thread);
        scheduler.mainIdle.notify_one();
        return;
    }
    scheduler.ready.push_back(thread);
    countReady(scheduler);
}

// With the only worker there ever was nothing gets into a slot or an own queue: it pays nothing.
bool anyQueued(const Scheduler &scheduler) {
    if (scheduler.workers.size() == 1)
        return false;
    for (const auto &worker : scheduler.workers)
        if (worker->next.load() || worker->queued.load() != 0)
            return true;
    return false;
}

void wakeWorker(Scheduler &scheduler) {
    if (scheduler.sleeping.load() > 0 && scheduler.spinning.load() == 0 &&
        compilerMutation() != 225) // mutation 225: no worker is woken
        scheduler.idle.notify_one();
}

void moveNextToQueue(Scheduler &scheduler, Worker &worker) {
    GreenThread *thread = nullptr;
    {
        std::lock_guard<std::mutex> lock(worker.queueLock);
        thread = worker.next.exchange(nullptr);
    }
    if (thread) {
        queueReady(scheduler, thread);
        wakeWorker(scheduler);
    }
}

void flushLocal(Scheduler &scheduler, Worker &worker) {
    if (scheduler.workers.size() == 1)
        return;
    if (worker.next.load(std::memory_order_relaxed))
        moveNextToQueue(scheduler, worker);
    while (GreenThread *thread = takeLocalQueue(worker)) {
        // mutation 741: the own queue of a worker that stops is forgotten
        if (compilerMutation() != 741)
            queueReady(scheduler, thread);
        wakeWorker(scheduler);
    }
}

namespace {

GreenThread *takeFromOthers(Scheduler &scheduler, const Worker &self) {
    for (const auto &other : scheduler.workers)
        if (other.get() != &self && other->queued.load() != 0 &&
            compilerMutation() != 742) // mutation 742: nothing is taken from another worker
            if (GreenThread *thread = takeLocalQueue(*other)) {
                SAQUT_LAB_HOOK(threadStolen());
                return thread;
            }
    return nullptr;
}

} // namespace

GreenThread *takeWork(Scheduler &scheduler, Worker &worker) {
    if (mainReserved(scheduler) && worker.index == 0 && compilerMutation() != 1092)
        return scheduler.mainReady.exchange(nullptr);
    if (scheduler.workers.size() == 1)
        return takeReady(scheduler);
    if (worker.next.load()) {
        if (worker.runsFromNext < kRunsFromNext ||
            (scheduler.ready.empty() && worker.queued.load() == 0)) {
            std::lock_guard<std::mutex> lock(worker.queueLock);
            if (GreenThread *next = worker.next.exchange(nullptr)) {
                ++worker.runsFromNext;
                return next;
            }
        }
        moveNextToQueue(scheduler, worker);
    }
    worker.runsFromNext = 0;
    // the shared queue and the own one take turns: neither starves the other
    bool sharedFirst = (++worker.picks & 1) != 0;
    GreenThread *thread = sharedFirst ? takeReady(scheduler) : takeLocalQueue(worker);
    if (!thread)
        thread = sharedFirst ? takeLocalQueue(worker) : takeReady(scheduler);
    return thread ? thread : takeFromOthers(scheduler, worker);
}

// Watches without the lock for work to show up. A thread in another worker's slot is left there
// unless it stays: then that worker is busy with something else, and it is returned as the victim.
// Two threads that message each other fill and empty a slot all the time, which keeps this worker
// awake, so that neither has to wake a sleeping worker on every message.
Worker *spinForWork(Scheduler &scheduler, const Worker &self, uint64_t &sequence) {
    uint64_t seen[kMaxWorkers] = {};
    int64_t since[kMaxWorkers] = {};
    int64_t now = nowNanos(), deadline = now + kSpinNanos;
    while (now < deadline) {
        if (scheduler.stop.load(std::memory_order_relaxed) ||
            scheduler.readyCount.load(std::memory_order_relaxed) != 0 ||
            scheduler.earliestWake.load(std::memory_order_relaxed) <= now)
            break;
        int count = scheduler.started.load(std::memory_order_acquire);
        for (int i = 0; i < count; ++i) {
            Worker *other = scheduler.slots[i].load(std::memory_order_relaxed);
            if (other == &self)
                continue;
            if (other->queued.load(std::memory_order_relaxed) != 0) {
                sequence = 0; // no slot to take: the caller looks at the queues
                return nullptr;
            }
            uint64_t current = other->nextSequence.load(std::memory_order_relaxed);
            if (current != seen[i]) {
                seen[i] = current;
                since[i] = now;
                deadline = now + kSpinNanos;
            } else if (other->next.load(std::memory_order_relaxed) &&
                       now - since[i] >= kStealNanos) {
                sequence = current;
                return other;
            }
        }
        for (int i = 0; i < 32; ++i)
            __builtin_ia32_pause();
        now = nowNanos();
    }
    return nullptr;
}

} // namespace saqut::rt
