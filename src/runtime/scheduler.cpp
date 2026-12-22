// Green thread scheduler of one isolate (NEXT-MISSION C2): a FIFO run queue, park/unpark, sleeping
// threads and the idle wait. One OS thread runs every green thread of the isolate; switching is
// cooperative (yield, park, sleep, a preemption safepoint). Deadlock (nobody can ever run again)
// ends the program.
#include "compiler/CompilerMutation.h"
#include "runtime/blocking.h"
#include "runtime/cycles.h"
#include "runtime/isolate.h"
#include "runtime/rt.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <poll.h>
#include <unistd.h>

namespace saqut::rt {

void contextSwitch(GreenThread *from, GreenThread *to);
void contextPrepare(GreenThread *thread, void (*entry)(GreenThread *));
void contextArrived();
void startSysmon();

namespace {

int64_t nowNanos() {
    timespec spec;
    clock_gettime(CLOCK_MONOTONIC, &spec);
    return (int64_t)spec.tv_sec * 1000000000ll + spec.tv_nsec;
}

// Test mode (SAQUT_SCHED_SEED=N): the next thread is picked from the run queue at random.
uint64_t gSeedState = 0;
bool gSeeded = false;
bool seedFromEnvironment() {
    static bool read = false;
    if (!read) {
        read = true;
        if (const char *text = std::getenv("SAQUT_SCHED_SEED")) {
            gSeedState = std::strtoull(text, nullptr, 10) * 2654435761u + 88172645463325252ull;
            gSeeded = true;
        }
    }
    return gSeeded;
}

GreenThread *takeReady(Isolate *isolate) {
    std::vector<size_t> runnable;
    for (size_t i = 0; i < isolate->ready.size(); ++i)
        if (mayRun(isolate->ready[i])) {
            runnable.push_back(i);
            if (!seedFromEnvironment())
                break;
        }
    if (runnable.empty())
        return nullptr;
    size_t index = runnable[0];
    if (seedFromEnvironment() && runnable.size() > 1) {
        gSeedState ^= gSeedState << 13;
        gSeedState ^= gSeedState >> 7;
        gSeedState ^= gSeedState << 17;
        index = runnable[(size_t)(gSeedState % runnable.size())];
    }
    GreenThread *thread = isolate->ready[index];
    isolate->ready.erase(isolate->ready.begin() + (long)index);
    isolate->readyCount.store(isolate->ready.size(), std::memory_order_relaxed);
    return thread;
}

void makeReady(Isolate *isolate, GreenThread *thread) {
    thread->state = ThreadState::Ready;
    isolate->ready.push_back(thread);
    isolate->readyCount.store(isolate->ready.size(), std::memory_order_relaxed);
}

void wakeSleepers(Isolate *isolate, int64_t now) {
    auto &sleepers = isolate->sleepers;
    for (size_t i = 0; i < sleepers.size();) {
        if (sleepers[i]->wakeAtNanos <= now) {
            makeReady(isolate, sleepers[i]);
            sleepers.erase(sleepers.begin() + (long)i);
        } else {
            ++i;
        }
    }
}

[[noreturn]] void deadlock() {
    std::fflush(stdout);
    std::fputs("fatal: all green threads are asleep (deadlock)\n", stderr);
    std::fflush(stderr);
    _exit(101);
}

// Returns the next thread to run; waits for a sleeper or a blocking call when nothing is ready.
GreenThread *pickNext(Isolate *isolate) {
    for (;;) {
        wakeSleepers(isolate, nowNanos());
        blockingDrainCompletions(isolate, [&](int64_t id) { unparkThread(isolate, id); });
        if (GreenThread *next = isolate->ready.empty() ? nullptr : takeReady(isolate))
            return next;
        int timeoutMs = -1;
        if (!isolate->sleepers.empty()) {
            int64_t earliest = isolate->sleepers[0]->wakeAtNanos;
            for (GreenThread *s : isolate->sleepers)
                earliest = std::min(earliest, s->wakeAtNanos);
            int64_t waitNanos = earliest - nowNanos();
            timeoutMs = waitNanos <= 0 ? 0 : (int)((waitNanos + 999999) / 1000000);
        } else if (isolate->pendingBlocking == 0 && !anyCallbackThread(isolate)) {
            deadlock();
        }
        pollfd descriptor{isolate->wakeFd, POLLIN, 0};
        poll(&descriptor, 1, timeoutMs);
    }
}

void switchFromTo(Isolate *isolate, GreenThread *from, GreenThread *to) {
    if (from == to) {
        to->state = ThreadState::Running;
        return;
    }
    to->state = ThreadState::Running;
    if (to->group)
        to->group->holder = to;
    isolate->current = to;
    isolate->sliceStartNanos = nowNanos();
    contextSwitch(from, to);
    // back on `from`: free the stacks of threads that finished while we were away
    for (GreenThread *dead : isolate->zombies)
        threadDestroy(dead);
    isolate->zombies.clear();
}

void threadEntry(GreenThread *self);

} // namespace

void unparkThread(Isolate *isolate, int64_t id) {
    if (id <= 0 || (size_t)id >= isolate->threads.size())
        return;
    GreenThread *thread = isolate->threads[(size_t)id];
    if (!thread || thread->state == ThreadState::Done)
        return;
    if (thread->state == ThreadState::Parked)
        makeReady(isolate, thread);
    else
        thread->unparkToken = true; // it is not parked yet: its next park returns at once
}

void discardThread(Isolate *isolate, GreenThread *thread) {
    auto drop = [&](auto &list) {
        list.erase(std::remove(list.begin(), list.end(), thread), list.end());
    };
    drop(isolate->ready);
    drop(isolate->sleepers);
    isolate->readyCount.store(isolate->ready.size(), std::memory_order_relaxed);
    thread->state = ThreadState::Done;
    --isolate->liveThreads;
    for (int64_t joiner : thread->joiners)
        unparkThread(isolate, joiner);
    isolate->threads[(size_t)thread->id] = nullptr;
    dropSpawnArgument(thread);
    releaseMemory(isolate, thread->memory, false); // it did not run to its end
    threadDestroy(thread);
}

void unparkAllThreads(Isolate *isolate) {
    for (size_t id = 1; id < isolate->threads.size(); ++id)
        unparkThread(isolate, (int64_t)id);
}

void registerMainThread(Isolate *isolate, GreenThread *main) {
    if (isolate->wakeFd < 0)
        isolate->wakeFd = blockingMakeWakeFd();
    isolate->threads.assign(1, nullptr);
    main->id = 1;
    isolate->threads.push_back(main);
    main->state = ThreadState::Running;
    isolate->current = main;
    isolate->liveThreads = 1;
    isolate->sliceStartNanos = nowNanos();
}

void destroyAllThreads(Isolate *isolate) {
    for (GreenThread *thread : isolate->threads)
        if (thread)
            threadDestroy(thread);
    for (GreenThread *dead : isolate->zombies)
        threadDestroy(dead);
    isolate->threads.clear();
    isolate->zombies.clear();
    isolate->ready.clear();
    isolate->sleepers.clear();
    if (isolate->wakeFd >= 0)
        close(isolate->wakeFd);
    isolate->wakeFd = -1;
    isolate->current = nullptr;
}

namespace {

void threadEntry(GreenThread *self) {
    contextArrived();
    Isolate *isolate = self->isolate;
    for (GreenThread *dead : isolate->zombies)
        threadDestroy(dead); // we arrive through a switch
    isolate->zombies.clear();
    if (self->entryWithArgument)
        self->entryWithArgument(self->argument);
    else
        self->entry();
    abandonCurrentThread(isolate, false);
}

} // namespace

namespace {

[[noreturn]] void finishThread(Isolate *isolate, bool panicked);

void finishPanicked(void *isolate) { finishThread(static_cast<Isolate *>(isolate), true); }

} // namespace

// After a panic the frames are dead and may have used up the stack, while the cleanup needs some:
// it starts again at the top.
[[noreturn]] void abandonCurrentThread(Isolate *isolate, bool panicked) {
    GreenThread *self = isolate->current;
    char *here = static_cast<char *>(__builtin_frame_address(0));
    char *top = static_cast<char *>(self->stackTop);
    if (panicked && here >= self->guardHigh && here < top) {
        if (kAsanFibers)
            asanUnpoisonStack(top - 64 * 1024, 64 * 1024);
        uintptr_t stack = (reinterpret_cast<uintptr_t>(top) - 256) & ~(uintptr_t)15;
        callOnStack(reinterpret_cast<void *>(stack), finishPanicked, isolate);
        __builtin_unreachable();
    }
    finishThread(isolate, panicked);
}

namespace {

// Finished (or abandoned after a panic): wake the joiners, give the stack back from the next
// thread, never return.
[[noreturn]] void finishThread(Isolate *isolate, bool panicked) {
    GreenThread *self = isolate->current;
    // after a panic the frames were never unwound: the heap is reclaimed as a whole (ADR-9/10)
    if (panicked)
        dropSpawnArgument(self);
    releaseMemory(isolate, self->memory, !panicked);
    self->state = ThreadState::Done;
    --isolate->liveThreads;
    for (int64_t joiner : self->joiners)
        unparkThread(isolate, joiner);
    self->joiners.clear();
    if (isolate->mainWaits && isolate->liveThreads == 1)
        unparkThread(isolate, 1);
    releaseBaton(self);
    GreenThread *next = pickNext(isolate);
    isolate->threads[(size_t)self->id] = nullptr; // the record dies with the stack
    isolate->zombies.push_back(self);
    switchFromTo(isolate, self, next);
    __builtin_unreachable();
}

GreenThread *newThread(Isolate *isolate, Memory *shared) {
    GreenThread *thread = threadCreate(isolate, config::kThreadStackBytes);
    if (shared == nullptr) {
        thread->memory = memoryCreate();
        thread->memory->registry = isolate->memories.size();
        isolate->memories.push_back(thread->memory);
    } else {
        thread->memory = shared;
        ++shared->users;
    }
    thread->id = (int64_t)isolate->threads.size();
    isolate->threads.push_back(thread);
    ++isolate->liveThreads;
    contextPrepare(thread, threadEntry);
    return thread;
}

} // namespace

int64_t spawnThreadWithArgument(Isolate *isolate, void (*entry)(int64_t), int64_t argument,
                                Memory *shared) {
    GreenThread *thread = newThread(isolate, shared);
    thread->entryWithArgument = entry;
    thread->argument = argument;
    thread->panicEndsThread = true;
    makeReady(isolate, thread);
    startSysmon();
    return thread->id;
}

extern "C" {

int64_t rt_spawn(void (*entry)()) {
    Isolate *isolate = currentIsolate();
    if (debugChecksEnabled())
        checkIsolateThread(isolate);
    GreenThread *thread = newThread(isolate, nullptr);
    thread->entry = entry;
    makeReady(isolate, thread);
    startSysmon();
    return thread->id;
}

void rt_yield() {
    Isolate *isolate = currentIsolate();
    if (debugChecksEnabled())
        checkIsolateThread(isolate);
    GreenThread *self = isolate->current;
    self->preempt = 0;
    if (isolate->ready.empty())
        return;
    makeReady(isolate, self);
    GreenThread *next = takeReady(isolate);
    switchFromTo(isolate, self, next);
}

// Preemption safepoint slow path (K-103): clears the flag and yields. A plain external function:
// the optimizer must assume it reads and writes any memory.
void rt_yield_preempted() {
    if (rt::preemptPollCounting()) { // test mode: count the poll, keep the flag set, do not yield
        rt::countPreemptPoll();
        return;
    }
    rt_yield();
}

void rt_park() {
    Isolate *isolate = currentIsolate();
    if (debugChecksEnabled())
        checkIsolateThread(isolate);
    GreenThread *self = isolate->current;
    if (self->unparkToken) {
        self->unparkToken = false;
        return;
    }
    self->state = ThreadState::Parked;
    releaseBaton(self);
    GreenThread *next = pickNext(isolate);
    switchFromTo(isolate, self, next);
}

void rt_unpark(int64_t id) { unparkThread(currentIsolate(), id); }

void rt_join(int64_t id) {
    Isolate *isolate = currentIsolate();
    if (id <= 0 || (size_t)id >= isolate->threads.size())
        return; // finished long ago (its record is gone)
    GreenThread *target = isolate->threads[(size_t)id];
    if (!target || target->state == ThreadState::Done)
        return;
    target->joiners.push_back(isolate->current->id);
    while (isolate->threads[(size_t)id] && isolate->threads[(size_t)id]->state != ThreadState::Done)
        rt_park();
}

void rt_sleep(int64_t milliseconds) {
    Isolate *isolate = currentIsolate();
    GreenThread *self = isolate->current;
    if (milliseconds <= 0)
        return rt_yield();
    self->wakeAtNanos = nowNanos() + milliseconds * 1000000ll;
    self->state = ThreadState::Sleeping;
    isolate->sleepers.push_back(self);
    releaseBaton(self);
    GreenThread *next = pickNext(isolate);
    switchFromTo(isolate, self, next);
}

bool rt_thread_alive(int64_t id) {
    Isolate *isolate = currentIsolate();
    if (id <= 0 || (size_t)id >= isolate->threads.size())
        return false;
    GreenThread *thread = isolate->threads[(size_t)id];
    return thread && thread->state != ThreadState::Done;
}

int64_t rt_thread_self() { return currentIsolate()->current->id; }
int64_t rt_thread_count() { return currentIsolate()->liveThreads; }

// Test primitive (K-107): a "blocking call" of `milliseconds` runs on a pool thread; the green
// thread parks and continues on its own isolate's OS thread when the call completes.
void rt_test_block(int64_t milliseconds) {
    Isolate *isolate = currentIsolate();
    ++isolate->pendingBlocking;
    blockingSubmit(isolate, isolate->current->id, milliseconds);
    rt_park();
}

} // extern "C"

} // namespace saqut::rt
