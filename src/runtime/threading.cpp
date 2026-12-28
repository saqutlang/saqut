// What a green thread does with the scheduler: spawn, yield, park, unpark, join, sleep and finish
// (docs/ADR.md ADR-9/8). Runs on green stacks; anything that has to happen after the thread's
// context is saved is left to the loop (scheduler.cpp).
#include "runtime/RuntimeFunctions.h"
#include "runtime/blocking.h"
#include "runtime/config.h"
#include "runtime/cycles.h"
#include "runtime/defer.h"
#include "runtime/graph.h"
#include "runtime/lab/Hooks.h"
#include "runtime/resources.h"
#include "runtime/rt.h"
#include "runtime/scheduler.h"
#include "runtime/tsan.h"
#include "support/CompilerMutation.h"

#include <cstdlib>
#include <ctime>

#ifdef SAQUT_ASAN_BUILD
#include <sanitizer/common_interface_defs.h>
#endif

namespace saqut::rt {

namespace {

// ASan: the first thing on a thread's stack after a switch into it.
void arrived([[maybe_unused]] GreenThread *thread) {
#ifdef SAQUT_ASAN_BUILD
    __sanitizer_finish_switch_fiber(thread->asanFakeStack, &thread->worker->stackBottom,
                                    &thread->worker->stackSize);
#endif
}

void threadEntry(GreenThread *self) {
    arrived(self);
    lab::threadStarted(self);
    if (self->entryWithArgument)
        self->entryWithArgument(self->argument);
    else
        self->entry();
    abandonCurrentThread(false);
}

// Thread 1: the program ends when its function returns.
struct MainCall {
    void (*function)(void *);
    void *argument;
};

void mainEntry(GreenThread *self) {
    arrived(self);
    auto *call = reinterpret_cast<MainCall *>(self->argument);
    lab::threadStarted(self);
    call->function(call->argument);
    lab::threadEnded(self);
    switchToScheduler(SwitchReason::ProgramEnd);
    std::abort();
}

// A record with its stack, ready to be switched to. No lock: it may map memory and fault pages in,
// and nobody can reach the thread before `registerThread`.
GreenThread *prepareThread(Isolate *isolate, size_t usableBytes, Memory *memory,
                           void (*entry)(GreenThread *)) {
    GreenThread *thread = threadCreate(isolate, usableBytes);
    thread->memory = memory;
    contextPrepare(thread, entry);
    return thread;
}

// Gives the thread its number and counts it as live. Needs the scheduler lock.
void registerThread(Scheduler &scheduler, GreenThread *thread) {
    int64_t id = scheduler.nextId++;
    thread->id.store(id);
    scheduler.live.emplace(id, thread);
    ++scheduler.liveThreads;
}

Memory *newMemory(Isolate *isolate) {
    Memory *memory = memoryCreate();
    std::lock_guard<std::mutex> lock(isolate->memoryLock);
    memory->registry = isolate->memories.size();
    isolate->memories.push_back(memory);
    return memory;
}

int64_t spawn(Isolate *isolate, void (*entry)(), void (*withArgument)(int64_t), int64_t argument,
              Memory *shared, GreenThread *owner, const void *spawnSite) {
    stackHeadroom();
    if (shared)
        ++shared->users; // the group's memory: only the holder of the baton touches it
    Memory *memory = shared ? shared : newMemory(isolate);
    startSysmon();
    Scheduler &scheduler = *isolate->scheduler;
    GreenThread *thread = prepareThread(isolate, config::kThreadStackBytes, memory, threadEntry);
    thread->entry = entry;
    thread->entryWithArgument = withArgument;
    thread->argument = argument;
    thread->panicEndsThread = withArgument != nullptr;
    thread->spawnSite = spawnSite;
    // the handles that came with the arguments are the new thread's before it can run or die
    if (withArgument && !shared && argument != 0 && resourcesListed())
        forEachSlot(reinterpret_cast<ObjHeader *>(argument),
                    [&](ObjHeader **slot) { resourceClaim(*slot, memory); });
    std::lock_guard<std::mutex> lock(scheduler.lock);
    registerThread(scheduler, thread);
    if (owner) { // a callback joins the group of the thread that registered it
        thread->group = owner->group;
        thread->grouped.store(true, std::memory_order_relaxed);
        thread->isCallback = true;
        if (saqut::compilerMutation() != 229) // mutation 229: callbacks have no birthplace
            thread->spawnSite = owner->spawnSite;
        thread->panicEndsThread = owner->panicEndsThread; // `main`'s callbacks end the program
        thread->group->members.push_back({thread, thread->id.load()});
        ++scheduler.callbackThreads;
    }
    int64_t id = thread->id.load();
    if (withArgument)
        becomeParallel(scheduler);
    makeReady(scheduler, thread);
    return id;
}

// Finished (or abandoned after a panic): give the memory back, then leave the stack for good. The
// loop wakes the joiners and takes the stack.
[[noreturn]] void finishThread(bool panicked) {
    GreenThread *self = currentThread();
    // after a panic the frames were never unwound: the heap is reclaimed as a whole (ADR-9/10)
    if (panicked) {
        dropSpawnArgument(self);
        // the group is gone (threadHandlePanic): close its handles while no lock is held; a
        // closer may park. Mutation 1008: a panic leaves them open.
        if (compilerMutation() != 1008)
            resourceCloseAll(self->memory);
    } else if (self->memory->users == 1) {
        if (compilerMutation() == 1006) // mutation 1006: a normal end closes too
            resourceCloseAll(self->memory);
        resourceDisown(self->memory);
    }
    releaseMemory(self->isolate, self->memory, !panicked);
    lab::threadEnded(self);
    switchToScheduler(SwitchReason::Finish);
    std::abort();
}

void finishPanicked(void *) { finishThread(true); }

// Test builds: mutations 744 and 745 hold a waker between winning a thread and queueing it, so that
// another member of a group can panic meanwhile (not on a callback thread: the panicking one has to
// run). 745 changes nothing else.
void widenWakeWindow([[maybe_unused]] GreenThread *thread) {
    int mutation = saqut::compilerMutation();
    if ((mutation == 744 || mutation == 745) && !thread->isCallback) {
        timespec wait{0, 5000000};
        nanosleep(&wait, nullptr);
    }
}

// Mutation 744 only: what was done when a group member could be won without the lock. The number
// read here is that of a dropped thread (0) when the drop came first, and the dead record is
// queued.
bool wokeDroppedMember(Scheduler &scheduler, GreenThread *thread) {
    if (saqut::compilerMutation() != 744)
        return false;
    int64_t woken = thread->id.load();
    if (!thread->grouped.load())
        return false;
    std::lock_guard<std::mutex> lock(scheduler.lock);
    if (thread->id.load() == woken)
        makeReady(scheduler, thread);
    return true;
}

} // namespace

void switchToScheduler(SwitchReason reason) {
    GreenThread *self = currentThread();
    Worker *worker = self->worker;
    worker->reason = reason;
#ifdef SAQUT_ASAN_BUILD
    __sanitizer_start_switch_fiber(reason == SwitchReason::Finish ? nullptr : &self->asanFakeStack,
                                   worker->stackBottom, worker->stackSize);
#endif
    tsanSwitchTo(worker->tsanFiber);
    lab::switchedOut(self);
    contextSwitch(&self->savedStackPointer, &worker->savedStackPointer);
    lab::switchedIn(self);
    arrived(self);
}

void schedulerCreate(Isolate *isolate) {
    // kept for good (and reachable, for the leak checker): a blocking call may finish after its
    // isolate is gone
    static std::mutex registryLock;
    static std::vector<Scheduler *> &registry = *new std::vector<Scheduler *>();
    isolate->scheduler = new Scheduler();
    std::lock_guard<std::mutex> lock(registryLock);
    registry.push_back(isolate->scheduler);
    isolate->scheduler->isolate = isolate;
    configureWorkers(*isolate->scheduler);
}

void schedulerRun(Isolate *isolate, size_t usableBytes, void (*entry)(void *), void *argument) {
    Scheduler &scheduler = *isolate->scheduler;
    MainCall call{entry, argument};
    auto first = std::make_unique<Worker>();
    first->isolate = isolate;
    Worker *worker = first.get();
    {
        std::lock_guard<std::mutex> lock(scheduler.lock);
        scheduler.stop = false;
        scheduler.parallel = false;
        scheduler.ownQueues = false;
        scheduler.reserveMain = false;
        scheduler.mainReady.store(nullptr);
        scheduler.nextId = 1;
        scheduler.workers.push_back(std::move(first));
        scheduler.slots[0].store(worker);
        scheduler.started.store(1);
        GreenThread *main = prepareThread(isolate, usableBytes, isolate->mainMemory, mainEntry);
        registerThread(scheduler, main);
        main->argument = reinterpret_cast<int64_t>(&call);
        makeReady(scheduler, main);
    }
    workerLoop(worker);
    // `stop` is set: no worker starts any more, the others leave their loops
    for (size_t i = 1; i < scheduler.workers.size(); ++i)
        scheduler.workers[i]->osThread.join();
    std::lock_guard<std::mutex> lock(scheduler.lock);
    scheduler.started.store(0);
    for (auto &[id, thread] : scheduler.live) { // main, and whatever was abandoned
        thread->id.store(0);
        thread->state.store(ThreadState::Done);
        threadDestroy(thread);
    }
    scheduler.live.clear();
    scheduler.ready.clear();
    scheduler.readyCount.store(0); // the own queues go with their workers
    scheduler.sleepers.clear();
    scheduler.earliestWake.store(INT64_MAX);
    scheduler.liveThreads = 0;
    scheduler.callbackThreads = 0;
    scheduler.pendingIo = 0;
    scheduler.busy = 0;
    scheduler.mainWaits = false;
    scheduler.workers.clear();
}

ThreadRef currentRef() {
    GreenThread *self = currentThread();
    return {self, self->id.load(std::memory_order_relaxed)};
}

void unparkThread(ThreadRef ref) {
    GreenThread *thread = ref.thread;
    if (thread->id.load() != ref.id)
        return;
    thread->unparkToken.store(true);
    ThreadState state = thread->state.load();
    if (!isParked(state))
        return; // its next park, or the loop that is parking it, sees the token
    stackHeadroom();
    Scheduler &scheduler = *thread->isolate->scheduler;
    Worker *waker = currentThread()->worker;
    if (!hasOwnQueues(scheduler) || state == ThreadState::ParkedMember ||
        keptApart(scheduler, thread, *waker)) {
        std::lock_guard<std::mutex> lock(scheduler.lock);
        unparkLocked(scheduler, ref, waker);
        return;
    }
    // Fails when it has become a member meanwhile: it has run since the token was stored.
    ThreadState parked = ThreadState::Parked;
    if (!thread->state.compare_exchange_strong(parked, ThreadState::Ready))
        return;
    // Won: it was parked outside any group, is in no queue and cannot run, so it cannot join one;
    // nothing but this call touches the record until it is queued. (The record may have gone to
    // another thread since the number was compared: then that one gets a spurious wake-up, which
    // every park allows, and the same holds for it.)
    widenWakeWindow(thread);
    if (wokeDroppedMember(scheduler, thread))
        return;
    queueWoken(*waker, thread);
    wakeForLocalWork(scheduler);
}

int64_t spawnThreadWithArgument(Isolate *isolate, void (*entry)(int64_t), int64_t argument,
                                Memory *shared, GreenThread *owner, const void *spawnSite) {
    return spawn(isolate, nullptr, entry, argument, shared, owner, spawnSite);
}

// After a panic the frames are dead and may have used up the stack, while the cleanup needs some:
// it starts again at the top.
[[noreturn]] void abandonCurrentThread(bool panicked) {
    GreenThread *self = currentThread();
    char *here = static_cast<char *>(__builtin_frame_address(0));
    char *top = static_cast<char *>(self->stackTop);
    if (panicked && here >= self->guardHigh && here < top) {
        if (kAsanFibers)
            asanUnpoisonStack(top - 64 * 1024, 64 * 1024);
        uintptr_t stack = (reinterpret_cast<uintptr_t>(top) - 256) & ~(uintptr_t)15;
        callOnStack(reinterpret_cast<void *>(stack), finishPanicked, nullptr);
        __builtin_unreachable();
    }
    finishThread(panicked);
}

extern "C" {

using namespace saqut::rt;

int64_t rt_spawn(void (*entry)()) {
    Isolate *isolate = currentIsolate();
    if (debugChecksEnabled())
        checkIsolateThread(isolate);
    return spawn(isolate, entry, nullptr, 0, nullptr, nullptr, nullptr);
}

void rt_yield() {
    GreenThread *self = currentThread();
    if (debugChecksEnabled())
        checkIsolateThread(self->isolate);
    __atomic_store_n(&self->preempt, (uint8_t)0, __ATOMIC_RELAXED);
    Scheduler &scheduler = *self->isolate->scheduler;
    Worker *worker = self->worker;
    bool apart = mainReserved(scheduler) && worker->index == 0;
    if (apart && isMainThread(self) && !scheduler.stop)
        return; // its worker runs nothing else
    // nobody to yield to, and no reason to leave this worker
    if (!apart && scheduler.readyCount.load(std::memory_order_relaxed) == 0 &&
        !worker->next.load(std::memory_order_relaxed) &&
        worker->queued.load(std::memory_order_relaxed) == 0 && !scheduler.stop &&
        worker->index < usableWorkers(scheduler) &&
        // mutation 1386: a sleeper whose time has come is nobody to yield to
        (saqut::compilerMutation() == 1386 || !sleeperDue(scheduler)))
        return;
    if (saqut::compilerMutation() == 224) {
        // mutation 224: the thread queues itself while it still runs on its stack
        std::lock_guard<std::mutex> lock(scheduler.lock);
        self->readyStamp = ++scheduler.stamp;
        queueReady(scheduler, self);
        wakeWorker(scheduler);
    }
    switchToScheduler(SwitchReason::Yield);
}

// Preemption safepoint slow path (K-103): clears the flag and yields. A plain external function:
// the optimizer must assume it reads and writes any memory.
void rt_yield_preempted() {
    if (preemptPollCounting()) { // test mode: count the poll, keep the flag set, do not yield
        countPreemptPoll();
        return;
    }
    SAQUT_LAB_HOOK(preempting(currentThread(), true));
    rt_yield();
    SAQUT_LAB_HOOK(preempting(currentThread(), false));
}

// Returns after an unpark, possibly for no reason the caller knows of: callers wait in a loop.
void rt_park() {
    GreenThread *self = currentThread();
    if (debugChecksEnabled())
        checkIsolateThread(self->isolate);
    if (self->unparkToken.exchange(false))
        return;
    switchToScheduler(SwitchReason::Park);
    // Whatever the unpark announced was published before its token, so it is visible from here on.
    self->unparkToken.exchange(false);
}

void rt_unpark(int64_t id) {
    stackHeadroom();
    Scheduler &scheduler = *currentIsolate()->scheduler;
    std::lock_guard<std::mutex> lock(scheduler.lock);
    auto found = scheduler.live.find(id);
    if (found != scheduler.live.end())
        unparkLocked(scheduler, {found->second, id}, currentThread()->worker);
}

void rt_join(int64_t id) {
    stackHeadroom();
    Scheduler &scheduler = *currentIsolate()->scheduler;
    GreenThread *target = nullptr;
    {
        std::lock_guard<std::mutex> lock(scheduler.lock);
        auto found = scheduler.live.find(id);
        if (found == scheduler.live.end())
            return; // finished long ago
        target = found->second;
        target->joiners.push_back(currentRef());
    }
    while (target->id.load() == id)
        parkForPeer();
}

void rt_sleep(int64_t milliseconds) {
    if (milliseconds <= 0)
        return rt_yield();
    sleepWithinPanic(nowNanos() + milliseconds * 1000000ll);
}

bool rt_thread_alive(int64_t id) {
    stackHeadroom();
    Scheduler &scheduler = *currentIsolate()->scheduler;
    std::lock_guard<std::mutex> lock(scheduler.lock);
    return scheduler.live.count(id) != 0;
}

int64_t rt_thread_self() { return currentThread()->id.load(std::memory_order_relaxed); }
int64_t rt_thread_count() { return currentIsolate()->scheduler->liveThreads.load(); }

// Test primitive (K-107): a "blocking call" of `milliseconds` runs on a pool thread; the green
// thread parks until the call completes.
void rt_test_block(int64_t milliseconds) {
    struct Sleep : BlockingJob {
        int64_t milliseconds;
        void run() override {
            timespec duration{(time_t)(milliseconds / 1000),
                              (long)(milliseconds % 1000) * 1000000L};
            nanosleep(&duration, nullptr);
        }
    };
    stackHeadroom();
    auto job = std::make_shared<Sleep>();
    job->milliseconds = milliseconds;
    runBlocking(job);
}

} // extern "C"
} // namespace saqut::rt
