// The loop of a worker (docs/ADR.md ADR-9/8): picks a ready thread, switches to it and does what
// the thread asked for when it switched back. Sleeping threads wait in a heap; a callback group
// takes turns with a baton. Nobody able to ever run again is a deadlock and ends the program.
#include "runtime/scheduler.h"
#include "compiler/CompilerMutation.h"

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

void countReady(Scheduler &scheduler) {
    scheduler.readyCount.store(scheduler.ready.size(), std::memory_order_relaxed);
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
    _exit(101);
}

// The next thread to run; waits for one. Null: the program is over.
GreenThread *pick(Scheduler &scheduler, std::unique_lock<std::mutex> &lock) {
    for (;;) {
        if (scheduler.stop)
            return nullptr;
        wakeSleepers(scheduler);
        if (GreenThread *next = takeReady(scheduler)) {
            ++scheduler.busy;
            return next;
        }
        // nothing runs, nothing is ready and nothing from outside can come
        if (scheduler.busy == 0 && scheduler.sleepers.empty() && scheduler.pendingBlocking == 0 &&
            scheduler.callbackThreads == 0)
            deadlock();
        ++scheduler.sleeping;
        if (scheduler.sleepers.empty()) {
            scheduler.idle.wait(lock);
        } else {
            std::chrono::nanoseconds until(scheduler.sleepers.front()->wakeAtNanos);
            scheduler.idle.wait_until(lock, std::chrono::steady_clock::time_point(until));
        }
        --scheduler.sleeping;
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
    contextSwitch(&worker.savedStackPointer, &thread->savedStackPointer);
#ifdef SAQUT_ASAN_BUILD
    __sanitizer_finish_switch_fiber(worker.asanFakeStack, nullptr, nullptr);
#endif
    worker.current.store(nullptr, std::memory_order_relaxed);
}

void park(Scheduler &scheduler, GreenThread *thread) {
    // The other side of unparkThread: it stores the token and then reads the state, this stores
    // the state and then reads the token. Both sequentially consistent, so at least one of the two
    // sees the other's write, and the compare-and-swap lets only one of them queue the thread.
    thread->state.store(ThreadState::Parked);
    ThreadState parked = ThreadState::Parked;
    if (compiler::compilerMutation() != 223 && // mutation 223: the token is not looked at again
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
}

// What `thread` asked for when it switched to the loop. Its context is saved by now.
void settle(Scheduler &scheduler, Worker &worker, GreenThread *thread) {
    --scheduler.busy;
    switch (worker.reason) {
    case SwitchReason::Yield: // it keeps its baton and goes to the back of the queue
        thread->state.store(ThreadState::Ready);
        thread->readyStamp = ++scheduler.stamp;
        scheduler.ready.push_back(thread);
        countReady(scheduler);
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
        threadDestroy(thread);
        break;
    case SwitchReason::ProgramEnd:
        scheduler.stop = true;
        scheduler.idle.notify_all();
        break;
    }
}

} // namespace

void makeReady(Scheduler &scheduler, GreenThread *thread) {
    thread->state.store(ThreadState::Ready);
    thread->readyStamp = ++scheduler.stamp;
    CallbackGroup *group = thread->group.get();
    if (group) {
        if (group->holder && group->holder != thread &&
            compiler::compilerMutation() != 209) { // mutation 209: callbacks interrupt their thread
            group->waiting.push_back(thread);
            return;
        }
        group->holder = thread;
    }
    scheduler.ready.push_back(thread);
    countReady(scheduler);
    if (scheduler.sleeping > 0)
        scheduler.idle.notify_one();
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
    auto at = std::upper_bound(
        scheduler.ready.begin(), scheduler.ready.end(), next,
        [](const GreenThread *a, const GreenThread *b) { return a->readyStamp < b->readyStamp; });
    scheduler.ready.insert(at, next);
    countReady(scheduler);
    if (scheduler.sleeping > 0)
        scheduler.idle.notify_one();
}

void unparkLocked(Scheduler &scheduler, ThreadRef ref) {
    GreenThread *thread = ref.thread;
    if (thread->id.load() != ref.id)
        return;
    thread->unparkToken.store(true);
    ThreadState parked = ThreadState::Parked;
    if (thread->state.compare_exchange_strong(parked, ThreadState::Ready))
        makeReady(scheduler, thread);
}

void retireThread(Scheduler &scheduler, GreenThread *thread) {
    thread->state.store(ThreadState::Done);
    scheduler.live.erase(thread->id.load());
    thread->id.store(0);
    --scheduler.liveThreads;
    if (thread->isCallback)
        --scheduler.callbackThreads;
    for (ThreadRef joiner : thread->joiners)
        unparkLocked(scheduler, joiner);
    thread->joiners.clear();
    auto main = scheduler.live.find(1);
    if (scheduler.mainWaits && scheduler.liveThreads == 1 && main != scheduler.live.end())
        unparkLocked(scheduler, {main->second, 1});
}

void workerLoop(Worker *worker) {
    Scheduler &scheduler = *worker->isolate->scheduler;
    Worker *outer = workerOfThisOsThread(); // a test may run a program from a green thread
    setWorkerOfThisOsThread(worker);
    std::unique_lock<std::mutex> lock(scheduler.lock);
    while (GreenThread *next = pick(scheduler, lock)) {
        lock.unlock();
        run(*worker, next);
        lock.lock();
        settle(scheduler, *worker, next);
    }
    setWorkerOfThisOsThread(outer);
}

} // namespace saqut::rt
