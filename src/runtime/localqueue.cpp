// The own run queue of a worker (docs/research/scheduler-queues.md): what a running thread wakes,
// and what yields, stays with its worker, without the shared scheduler lock. Used only with several
// workers, and only for threads outside callback groups: a group's baton, sleeping, finishing and
// everything that comes from outside go through the scheduler lock.
#include "runtime/lab/Hooks.h"
#include "runtime/scheduler.h"
#include "support/CompilerMutation.h"

namespace saqut::rt {

namespace {

// Every so many picks a worker looks under the lock although it has work of its own.
constexpr uint64_t kPicksBetweenLooks = 61;

} // namespace

void queueLocal(Worker &worker, GreenThread *thread) {
    SAQUT_LAB_HOOK(threadReadied(thread));
    std::lock_guard<std::mutex> lock(worker.queueLock);
    worker.queue.push_back(thread);
    worker.queued.store(worker.queue.size());
}

void queueWoken(Worker &worker, GreenThread *thread) {
    SAQUT_LAB_HOOK(threadReadied(thread));
    std::lock_guard<std::mutex> lock(worker.queueLock);
    if (!worker.next.load(std::memory_order_relaxed)) {
        worker.next.store(thread);
        worker.nextSequence.fetch_add(1, std::memory_order_relaxed);
    } else {
        worker.queue.push_back(thread);
        worker.queued.store(worker.queue.size());
    }
}

GreenThread *takeLocalQueue(Worker &worker) {
    // nothing there: no lock (one worker never puts anything here and pays nothing)
    if (worker.queued.load(std::memory_order_relaxed) == 0)
        return nullptr;
    std::lock_guard<std::mutex> lock(worker.queueLock);
    if (worker.queue.empty())
        return nullptr;
    GreenThread *thread = worker.queue.front();
    worker.queue.pop_front();
    worker.queued.store(worker.queue.size());
    return thread;
}

void wakeForLocalWork(Scheduler &scheduler) {
    if (scheduler.sleeping.load() == 0 || scheduler.spinning.load() != 0)
        return;
    // under the lock: a worker that has looked at the queues and not yet waits is waiting by now
    std::lock_guard<std::mutex> lock(scheduler.lock);
    wakeWorker(scheduler);
}

GreenThread *takeOwn(Scheduler &scheduler, Worker &worker) {
    if (!hasOwnQueues(scheduler) || scheduler.stop || worker.index >= usableWorkers(scheduler) ||
        scheduler.readyCount.load(std::memory_order_relaxed) != 0)
        return nullptr;
    // mutation 743: a worker with work of its own never looks at the sleepers or the others
    if (compilerMutation() != 743) {
        if (++worker.picks % kPicksBetweenLooks == 0)
            return nullptr;
        int64_t due = scheduler.earliestWake.load(std::memory_order_relaxed);
        if (due != INT64_MAX && due <= nowNanos())
            return nullptr;
    }
    std::lock_guard<std::mutex> lock(worker.queueLock);
    if (GreenThread *next = worker.next.load(std::memory_order_relaxed)) {
        if (worker.runsFromNext < kRunsFromNext || worker.queue.empty()) {
            worker.next.store(nullptr);
            ++worker.runsFromNext;
            return next;
        }
        worker.next.store(nullptr);
        worker.queue.push_back(next);
    }
    worker.runsFromNext = 0;
    if (worker.queue.empty())
        return nullptr;
    GreenThread *thread = worker.queue.front();
    worker.queue.pop_front();
    worker.queued.store(worker.queue.size());
    return thread;
}

bool settleOwn(Scheduler &scheduler, Worker &worker, GreenThread *thread) {
    if (!hasOwnQueues(scheduler) || thread->grouped.load(std::memory_order_relaxed) ||
        keptApart(scheduler, thread, worker))
        return false;
    if (worker.reason == SwitchReason::Yield && compilerMutation() != 224) {
        thread->state.store(ThreadState::Ready);
        queueLocal(worker, thread);
    } else if (worker.reason == SwitchReason::Park) {
        // the order of `park` (scheduler.cpp): state first, then the token
        thread->state.store(ThreadState::Parked);
        ThreadState parked = ThreadState::Parked;
        if (compilerMutation() == 223 || !thread->unparkToken.load() ||
            !thread->state.compare_exchange_strong(parked, ThreadState::Ready))
            return true;
        queueLocal(worker, thread);
    } else {
        return false;
    }
    wakeForLocalWork(scheduler);
    return true;
}

} // namespace saqut::rt
