// Language threads (`spawn`, DECISIONS.md K-120, K-121): green threads of one isolate that run one
// function with one argument. The runtime knows nothing about channels or values.
//  - A panic ends only the spawned thread: its stack is abandoned, the others go on (K-120/12, 17);
//  the reason is
//    printed to stderr in debug checking mode only. A panic on the main thread ends the program as
//    usual.
//  - `main` returning waits until every other thread is done (K-120/10); a second Ctrl-C forces the
//  exit.
#include "compiler/CompilerMutation.h"
#include "runtime/config.h"
#include "runtime/cycles.h"
#include "runtime/handle.h"
#include "runtime/isolate.h"
#include "runtime/rt.h"
#include "runtime/scheduler.h"

#include <algorithm>
#include <atomic>
#include <csignal>
#include <cstdio>
#include <thread>
#include <unistd.h>

extern "C" void rt_park();

namespace saqut::rt {

namespace {

std::atomic<int> gInterrupts{0};
std::atomic<int64_t> gMaxRunning{1};
std::atomic<bool> gThreadPanicked{false};

void interrupted(int) {
    if (gInterrupts.fetch_add(1) >= 1)
        _exit(130); // the second Ctrl-C forces the exit (K-120/6)
}

} // namespace

bool anyThreadPanicked() { return gThreadPanicked.load(); }

bool threadHandlePanic(int32_t code, const char *file, int32_t line, int32_t col) {
    GreenThread *thread = currentThread();
    if (!thread->panicEndsThread)
        return false;
    if (debugChecksEnabled()) { // release prints nothing (K-120/6)
        std::fflush(stdout);
        std::fprintf(stderr, "panic: %s at %s:%d:%d\n", panicMessage(code),
                     file ? file : "<unknown>", line, col);
        std::fflush(stderr);
    }
    if (compiler::compilerMutation() == 190)
        return false; // mutation 190: a panic in a thread ends the program
    gThreadPanicked.store(true);
    dropCallbackGroup(thread->isolate); // the thread and its callbacks end together (K-120/17)
    abandonCurrentThread(true);
}

} // namespace saqut::rt

extern "C" {

using namespace saqut::rt;

// `spawn f(args)`: `entry(argument)` on a new green thread; the argument is opaque (the frontend
// packs the values).
int64_t rt_spawn_with(void (*entry)(int64_t), int64_t argument) {
    Isolate *isolate = currentIsolate();
    if (debugChecksEnabled())
        checkIsolateThread(isolate);
    if (argument != 0) // the box of the arguments crosses to the new thread
        crossArguments(reinterpret_cast<ObjHeader *>(argument));
    return spawnThreadWithArgument(isolate, entry, argument);
}

// `onMessage`: like `spawn`, but the thread belongs to the registering one (callback.cpp).
int64_t rt_callback_with(void (*entry)(int64_t), int64_t argument) {
    Isolate *isolate = currentIsolate();
    if (debugChecksEnabled())
        checkIsolateThread(isolate);
    return spawnCallbackThread(isolate, entry, argument);
}

// Called by `@main` after the user's `main` returned, before the globals are released.
void rt_wait_threads() {
    Isolate *isolate = currentIsolate();
    if (saqut::compiler::compilerMutation() == 191)
        return; // mutation 191: `main` does not wait for the threads
    Scheduler &scheduler = *isolate->scheduler;
    if (scheduler.liveThreads <= 1)
        return;
    std::signal(SIGINT, interrupted);
    {
        std::lock_guard<std::mutex> lock(scheduler.lock);
        scheduler.mainWaits = true;
    }
    while (scheduler.liveThreads > 1)
        rt_park();
    std::lock_guard<std::mutex> lock(scheduler.lock);
    scheduler.mainWaits = false;
}

// Scheduler settings (std/thread.sqt). One OS thread runs all green threads, so the limit is stored
// and read back; preemption can be switched off at run time (the sysmon thread then sets no flag).
int64_t rt_cpu_count() { return (int64_t)std::max(1u, std::thread::hardware_concurrency()); }
void rt_set_max_running(int64_t n) { gMaxRunning.store(n < 1 ? 1 : n); }
int64_t rt_max_running() { return gMaxRunning.load(); }
void rt_set_preemption(int64_t on) { saqut::rt::setRuntimePreemption(on != 0); }

} // extern "C"
