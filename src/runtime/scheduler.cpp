// The loop of a worker (docs/ADR.md ADR-9/8): picks a ready thread, switches to it and does what
// the thread asked for when it switched back. Sleeping threads wait in a heap; a callback group
// takes turns with a baton. Nobody able to ever run again is a deadlock and ends the program.
#include "runtime/lab/Hooks.h"
#include "runtime/scheduler.h"
#include "runtime/terminal_mode.h"
#include "runtime/tsan.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <unistd.h>

#ifdef SAQUT_ASAN_BUILD
#include <sanitizer/common_interface_defs.h>
#endif

namespace saqut::rt {

int64_t nowNanos() {
    timespec spec;
    clock_gettime(CLOCK_MONOTONIC, &spec);
    return (int64_t)spec.tv_sec * 1000000000ll + spec.tv_nsec;
}

namespace {

bool laterWake(const GreenThread *a, const GreenThread *b) {
    return a->wakeAtNanos > b->wakeAtNanos ||
           (a->wakeAtNanos == b->wakeAtNanos && a->readyStamp > b->readyStamp);
}

void noteEarliest(Scheduler &scheduler) {
    scheduler.earliestWake.store(
        scheduler.sleepers.empty() ? INT64_MAX : scheduler.sleepers.front()->wakeAtNanos,
        std::memory_order_relaxed);
}

void wakeSleepers(Scheduler &scheduler) {
    if (scheduler.sleepers.empty())
        return;
    int64_t now = nowNanos();
    auto &heap = scheduler.sleepers;
    while (!heap.empty() && heap.front()->wakeAtNanos <= now) {
        std::pop_heap(heap.begin(), heap.end(), laterWake);
        GreenThread *thread = heap.back();
        heap.pop_back();
        makeReady(scheduler, thread);
    }
    noteEarliest(scheduler);
}

[[noreturn]] void deadlock() {
    std::fflush(stdout);
    std::fputs("fatal: all green threads are asleep (deadlock)\n", stderr);
    std::fflush(stderr);
    endProcess(101);
}

// Counts itself as sleeping and then looks at the queues once more: whoever queued a thread without
// the lock either sees the count and wakes it, or the thread is seen here.
void sleepIdle(Scheduler &scheduler, std::unique_lock<std::mutex> &lock) {
    ++scheduler.sleeping;
    bool work = false;
    for (const auto &worker : scheduler.workers)
        // a slot counts only while nobody spins: the spinning worker watches the slots
        work = work || worker->queued.load() != 0 ||
               (scheduler.spinning.load() == 0 && worker->next.load() != nullptr);
    if (work) {
    } else if (scheduler.sleepers.empty()) {
        scheduler.idle.wait(lock);
    } else {
        std::chrono::nanoseconds until(scheduler.sleepers.front()->wakeAtNanos);
        scheduler.idle.wait_until(lock, std::chrono::steady_clock::time_point(until));
    }
    --scheduler.sleeping;
}

// The first worker when it is `main`'s own: it has nothing to do until `main` can run again. It is
// not among the `sleeping` ones, which are woken for any thread.
void sleepReserved(Scheduler &scheduler, std::unique_lock<std::mutex> &lock) {
    if (scheduler.mainReady.load() != nullptr)
        return;
    if (scheduler.sleepers.empty()) {
        scheduler.mainIdle.wait(lock);
    } else {
        std::chrono::nanoseconds until(scheduler.sleepers.front()->wakeAtNanos);
        scheduler.mainIdle.wait_until(lock, std::chrono::steady_clock::time_point(until));
    }
}

GreenThread *steal(Scheduler &scheduler, std::unique_lock<std::mutex> &lock, Worker &worker) {
    ++scheduler.spinning;
    lock.unlock();
    uint64_t sequence = 0;
    Worker *victim = spinForWork(scheduler, worker, sequence);
    lock.lock();
    --scheduler.spinning;
    if (!victim)
        return nullptr;
    std::lock_guard<std::mutex> slot(victim->queueLock);
    if (victim->nextSequence.load(std::memory_order_relaxed) != sequence)
        return nullptr;
    GreenThread *thread = victim->next.exchange(nullptr);
    SAQUT_LAB_HOOK(threadStolen());
    return thread;
}

// The next thread to run; waits for one. Null: the program is over.
GreenThread *pick(Scheduler &scheduler, std::unique_lock<std::mutex> &lock, Worker &worker) {
    bool spun = false;
    bool flushed = false; // once per wait: another worker may go on printing
    for (;;) {
        if (scheduler.stop)
            return nullptr;
        if (worker.onDuty) { // back under the lock: it runs nothing
            worker.onDuty = false;
            --scheduler.busy;
        }
        bool reserved = mainReserved(scheduler) && worker.index == 0;
        if (!hasOwnQueues(scheduler) || worker.index >= usableWorkers(scheduler) || reserved)
            flushLocal(scheduler, worker);
        if (worker.index >= usableWorkers(scheduler)) {
            if (!scheduler.ready.empty())
                wakeWorker(scheduler);
            SAQUT_LAB_HOOK(workerSurplus(true));
            scheduler.inactive.wait(lock);
            SAQUT_LAB_HOOK(workerSurplus(false));
            continue;
        }
        wakeSleepers(scheduler);
        GreenThread *next = takeWork(scheduler, worker);
        if (!next && !reserved && usableWorkers(scheduler) > 1 && scheduler.spinning == 0 &&
            !spun) {
            next = steal(scheduler, lock, worker);
            spun = next == nullptr;
            if (!next)
                continue; // look once more before sleeping
        }
        if (next) {
            ++scheduler.busy;
            worker.onDuty = true;
            // somebody has to watch what is left over
            if (!scheduler.ready.empty() || anyQueued(scheduler))
                wakeWorker(scheduler);
            return next;
        }
        // nothing runs, nothing is ready and nothing from outside can come
        if (scheduler.busy == 0 && scheduler.ready.empty() &&
            scheduler.mainReady.load() == nullptr && scheduler.sleepers.empty() &&
            scheduler.pendingBlocking == 0 && scheduler.callbackThreads == 0 &&
            scheduler.pendingIo == 0 && !anyQueued(scheduler))
            deadlock();
        if (spun && scheduler.spinning == 0 && anyQueued(scheduler)) {
            spun = false; // a filled slot or queue needs a watcher
            continue;
        }
        if (!flushed && idleOutputPending()) {
            lock.unlock();
            flushIdleOutput();
            lock.lock();
            flushed = true;
            continue; // the lock was released: look again
        }
        flushed = false;
        if (reserved)
            sleepReserved(scheduler, lock);
        else
            sleepIdle(scheduler, lock);
        spun = false;
    }
}

void run(Worker &worker, GreenThread *thread) {
    thread->worker = &worker;
    thread->state.store(ThreadState::Running);
    worker.current.store(thread, std::memory_order_relaxed);
    worker.sliceStartNanos.store(nowNanos(), std::memory_order_relaxed);
#ifdef SAQUT_ASAN_BUILD
    __sanitizer_start_switch_fiber(&worker.asanFakeStack, thread->guardHigh, thread->usableBytes);
#endif
    tsanSwitchTo(thread->tsanFiber);
    SAQUT_LAB_HOOK(threadRunning(thread, worker.index,
                                 worker.index == 0 && mainReserved(*worker.isolate->scheduler)));
    contextSwitch(&worker.savedStackPointer, &thread->savedStackPointer);
#ifdef SAQUT_ASAN_BUILD
    __sanitizer_finish_switch_fiber(worker.asanFakeStack, nullptr, nullptr);
#endif
    SAQUT_LAB_HOOK(threadStopped(thread));
    worker.current.store(nullptr, std::memory_order_relaxed);
}

void park(Scheduler &scheduler, GreenThread *thread) {
    // The other side of unparkThread: it stores the token and then reads the state, this stores
    // the state and then reads the token. Both sequentially consistent, so at least one of the two
    // sees the other's write, and the compare-and-swap lets only one of them queue the thread.
    // mutation 744: a group member parks like any other thread and is woken without the lock
    ThreadState parked = thread->grouped.load() && compilerMutation() != 744
                             ? ThreadState::ParkedMember
                             : ThreadState::Parked;
    thread->state.store(parked);
    if (compilerMutation() != 223 && // mutation 223: the token is not looked at again
        thread->unparkToken.load() &&
        thread->state.compare_exchange_strong(parked, ThreadState::Ready))
        makeReady(scheduler, thread);
    else
        releaseBaton(scheduler, thread);
}

void sleepUntil(Scheduler &scheduler, GreenThread *thread) {
    thread->state.store(ThreadState::Sleeping);
    thread->readyStamp = ++scheduler.stamp;
    scheduler.sleepers.push_back(thread);
    std::push_heap(scheduler.sleepers.begin(), scheduler.sleepers.end(), laterWake);
    noteEarliest(scheduler);
    releaseBaton(scheduler, thread);
    if (scheduler.sleepers.front() == thread)
        wakeWorker(scheduler);
}

// What `thread` asked for when it switched to the loop. Its context is saved by now. A finished
// thread's record is given back by the caller, without the lock.
void settle(Scheduler &scheduler, Worker &worker, GreenThread *thread) {
    switch (worker.reason) {
    case SwitchReason::Yield: // it keeps its baton and goes to the back of the queue
        if (compilerMutation() == 224)
            break; // mutation 224: it has queued itself already
        thread->state.store(ThreadState::Ready);
        thread->readyStamp = ++scheduler.stamp;
        queueReady(scheduler, thread);
        break;
    case SwitchReason::Park:
        park(scheduler, thread);
        break;
    case SwitchReason::Sleep:
        sleepUntil(scheduler, thread);
        break;
    case SwitchReason::Finish:
        retireThread(scheduler, thread);
        releaseBaton(scheduler, thread);
        break;
    case SwitchReason::ProgramEnd:
        scheduler.stop = true;
        scheduler.idle.notify_all();
        scheduler.inactive.notify_all();
        scheduler.mainIdle.notify_all();
        for (const auto &other : scheduler.workers) // back to their loops at the next safepoint
            if (GreenThread *running = other->current.load(std::memory_order_relaxed))
                __atomic_store_n(&running->preempt, (uint8_t)1, __ATOMIC_RELAXED);
        break;
    }
}

} // namespace

void makeReady(Scheduler &scheduler, GreenThread *thread, Worker *waker) {
    thread->state.store(ThreadState::Ready);
    thread->readyStamp = ++scheduler.stamp;
    CallbackGroup *group = thread->group.get();
    if (group) {
        if (group->holder && group->holder != thread &&
            compilerMutation() != 209) { // mutation 209: callbacks interrupt their thread
            group->waiting.push_back(thread);
            return;
        }
        group->holder = thread;
    }
    if (waker && !group && hasOwnQueues(scheduler) && !keptApart(scheduler, thread, *waker)) {
        queueWoken(*waker, thread);
    } else {
        queueReady(scheduler, thread);
    }
    wakeWorker(scheduler);
}

void forgetSleeper(Scheduler &scheduler, GreenThread *thread) {
    auto &heap = scheduler.sleepers;
    auto end = std::remove(heap.begin(), heap.end(), thread);
    if (end == heap.end())
        return;
    heap.erase(end, heap.end());
    std::make_heap(heap.begin(), heap.end(), laterWake);
    noteEarliest(scheduler);
}

// The group's member that has waited longest takes over, at the place in the queue its age gives
// it.
void releaseBaton(Scheduler &scheduler, GreenThread *thread) {
    CallbackGroup *group = thread->group.get();
    if (!group || group->holder != thread)
        return;
    group->holder = nullptr;
    if (group->waiting.empty())
        return;
    GreenThread *next = group->waiting.front();
    group->waiting.pop_front();
    group->holder = next;
    if (mainReserved(scheduler) && isMainThread(next)) {
        queueReady(scheduler, next);
        return;
    }
    auto at = std::upper_bound(
        scheduler.ready.begin(), scheduler.ready.end(), next,
        [](const GreenThread *a, const GreenThread *b) { return a->readyStamp < b->readyStamp; });
    SAQUT_LAB_HOOK(threadReadied(next));
    scheduler.ready.insert(at, next);
    countReady(scheduler);
    wakeWorker(scheduler);
}

void unparkLocked(Scheduler &scheduler, ThreadRef ref, Worker *waker) {
    GreenThread *thread = ref.thread;
    if (thread->id.load() != ref.id)
        return;
    thread->unparkToken.store(true);
    ThreadState seen = thread->state.load();
    // if the state changes in between, the thread has run since the token was stored
    if (isParked(seen) && thread->state.compare_exchange_strong(seen, ThreadState::Ready))
        makeReady(scheduler, thread, waker);
}

void retireThread(Scheduler &scheduler, GreenThread *thread) {
    thread->state.store(ThreadState::Done);
    scheduler.live.erase(thread->id.load());
    thread->id.store(0);
    --scheduler.liveThreads;
    if (thread->isCallback)
        --scheduler.callbackThreads;
    if (thread->waitingIo) { // it died while it waited (its callback group panicked)
        thread->waitingIo = false;
        if (compilerMutation() != 370)
            --scheduler.pendingIo;
    }
    for (ThreadRef joiner : thread->joiners)
        unparkLocked(scheduler, joiner);
    std::vector<ThreadRef>().swap(thread->joiners); // the pooled record keeps no memory
    auto main = scheduler.live.find(1);
    if (scheduler.mainWaits && scheduler.liveThreads == 1 && main != scheduler.live.end())
        unparkLocked(scheduler, {main->second, 1});
}

void workerLoop(Worker *worker) {
    Scheduler &scheduler = *worker->isolate->scheduler;
    Worker *outer = workerOfThisOsThread(); // a test may run a program from a green thread
    setWorkerOfThisOsThread(worker);
    worker->tsanFiber = tsanThisFiber();
    SAQUT_LAB_HOOK(workerStarted(worker->index));
    std::unique_lock<std::mutex> lock(scheduler.lock);
    while (GreenThread *next = pick(scheduler, lock, *worker)) {
        lock.unlock();
        // as long as only the own queue is concerned, the lock is left alone
        do {
            run(*worker, next);
            if (!settleOwn(scheduler, *worker, next))
                break;
            next = takeOwn(scheduler, *worker);
        } while (next);
        lock.lock();
        if (!next)
            continue;
        bool finished = worker->reason == SwitchReason::Finish;
        settle(scheduler, *worker, next);
        if (finished) { // unlisted by now: a late unpark finds another number on the record
            lock.unlock();
            threadDestroy(next);
            lock.lock();
        }
    }
    setWorkerOfThisOsThread(outer);
}

} // namespace saqut::rt
