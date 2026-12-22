// The ready threads (docs/ADR.md ADR-9/8): one queue for all workers, plus one slot per worker for
// the thread its running one has just woken. An idle worker watches the slots for a moment before
// it sleeps.
#include "compiler/CompilerMutation.h"
#include "runtime/scheduler.h"

#include <cstdlib>

namespace saqut::rt {

namespace {

constexpr int kRunsFromNext = 32;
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
    scheduler.ready.push_back(thread);
    countReady(scheduler);
}

bool anyNext(const Scheduler &scheduler) {
    for (const auto &worker : scheduler.workers)
        if (worker->next.load(std::memory_order_relaxed))
            return true;
    return false;
}

void wakeWorker(Scheduler &scheduler) {
    if (scheduler.sleeping > 0 && scheduler.spinning == 0 &&
        compiler::compilerMutation() != 225) // mutation 225: no worker is woken
        scheduler.idle.notify_one();
}

void moveNextToQueue(Scheduler &scheduler, Worker &worker) {
    if (GreenThread *thread = worker.next.load(std::memory_order_relaxed)) {
        worker.next.store(nullptr, std::memory_order_relaxed);
        queueReady(scheduler, thread);
        wakeWorker(scheduler);
    }
}

GreenThread *takeWork(Scheduler &scheduler, Worker &worker) {
    GreenThread *next = worker.next.load(std::memory_order_relaxed);
    if (next) {
        if (worker.runsFromNext < kRunsFromNext || scheduler.ready.empty()) {
            worker.next.store(nullptr, std::memory_order_relaxed);
            ++worker.runsFromNext;
            return next;
        }
        moveNextToQueue(scheduler, worker);
    }
    worker.runsFromNext = 0;
    return takeReady(scheduler);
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
