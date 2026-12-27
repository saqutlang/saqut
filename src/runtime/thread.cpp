// Language threads (`spawn`, DECISIONS.md K-120, K-121): green threads of one isolate that run one
// function with one argument. The runtime knows nothing about channels or values.
//  - A panic ends only the spawned thread: its stack is abandoned, the others go on (K-120/12, 17).
//    One line on stderr names the reason, the place and the `spawn` of the thread (K-128). A panic
//    on the main thread ends the program as usual.
//  - `main` returning waits until every other thread is done (K-120/10); a second Ctrl-C forces the
//  exit.
#include "runtime/RuntimeFunctions.h"
#include "runtime/config.h"
#include "runtime/cycles.h"
#include "runtime/defer.h"
#include "runtime/handle.h"
#include "runtime/isolate.h"
#include "runtime/lab/Hooks.h"
#include "runtime/rt.h"
#include "runtime/scheduler.h"
#include "runtime/terminal_mode.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <atomic>
#include <csignal>
#include <cstdio>
#include <thread>
#include <unistd.h>

namespace saqut::rt {

namespace {

std::atomic<int> gInterrupts{0};
std::atomic<bool> gThreadPanicked{false};

// One line, one `write`: lines of threads that die at the same time do not mix (up to PIPE_BUF into
// a pipe). The stack buffer keeps an out-of-memory panic free of allocations.
void reportThreadPanic(int32_t code, const char *file, int32_t line, int32_t col,
                       const void *site) {
    std::fflush(stdout); // what the program printed before comes first
    char text[4096];
    // a stack overflow has no known place; mutation 1172: a made-up one is printed for a thread
    bool placeless = !file && code == PANIC_STACK_OVERFLOW && compilerMutation() != 1172;
    int length = placeless
                     ? std::snprintf(text, sizeof text, "panic: %s", panicMessage(code))
                     : std::snprintf(text, sizeof text, "panic: %s at %s:%d:%d", panicMessage(code),
                                     file ? file : "<unknown>", line, col);
    length = std::min(length, (int)sizeof text - 2);
    if (site) {
        length += std::snprintf(text + length, sizeof text - 1 - length, " (thread spawned at %s)",
                                stringText(site));
        length = std::min(length, (int)sizeof text - 2);
    }
    text[length++] = '\n';
    if (compilerMutation() == 232) { // mutation 232: the line goes out in two pieces
        ssize_t half = write(STDERR_FILENO, text, (size_t)length / 2);
        usleep(100);
        ssize_t rest = write(STDERR_FILENO, text + length / 2, (size_t)(length - length / 2));
        (void)half, (void)rest;
        return;
    }
    ssize_t written = write(STDERR_FILENO, text, (size_t)length);
    (void)written; // nothing to do about a closed stderr
}

void interrupted(int) {
    if (gInterrupts.fetch_add(1) >= 1) {
#ifdef SAQUT_LAB // the report is not written inside a signal handler
        if (lab::endFromThread(130))
            return;
#endif
        endProcess(130); // the second Ctrl-C forces the exit (K-120/6)
    }
}

} // namespace

bool anyThreadPanicked() { return gThreadPanicked.load(); }

bool threadHandlePanic(int32_t code, const char *file, int32_t line, int32_t col) {
    GreenThread *thread = currentThread();
    if (!thread->panicEndsThread)
        return false;
    if (compilerMutation() == 190)
        return false; // mutation 190: a panic in a thread ends the program
    // mutation 231: only debug checking prints the line (as before K-128)
    if (compilerMutation() != 231 || debugChecksEnabled())
        reportThreadPanic(code, file, line, col, thread->spawnSite);
    gThreadPanicked.store(true);
    runPanicDeferred(code);
    dropCallbackGroup(thread->isolate); // the thread and its callbacks end together (K-120/17)
    abandonCurrentThread(true);
}

extern "C" {

using namespace saqut::rt;

// `spawn f(args)`: `entry(argument)` on a new green thread; the argument is opaque (the frontend
// packs the values). `spawnSite` is a constant string, `file:line:column` of the statement.
int64_t rt_spawn_with(void (*entry)(int64_t), int64_t argument, const void *spawnSite) {
    Isolate *isolate = currentIsolate();
    if (debugChecksEnabled())
        checkIsolateThread(isolate);
    if (argument != 0) // the box of the arguments crosses to the new thread
        crossArguments(reinterpret_cast<ObjHeader *>(argument));
    return spawnThreadWithArgument(isolate, entry, argument, nullptr, nullptr, spawnSite);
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
    if (saqut::compilerMutation() == 191)
        return; // mutation 191: `main` does not wait for the threads
    Scheduler &scheduler = *isolate->scheduler;
    if (scheduler.liveThreads <= 1)
        return;
    // a program that listens to Ctrl-C (`signals`) keeps its channel
    std::unique_lock<std::mutex> handlers(signalHandlerLock());
    struct sigaction current{};
    sigaction(SIGINT, nullptr, &current);
    // mutation 411: the runtime takes Ctrl-C away from the program
    if (isDefaultAction(current) || current.sa_handler == SIG_IGN || compilerMutation() == 411)
        std::signal(SIGINT, interrupted);
    handlers.unlock();
    {
        std::lock_guard<std::mutex> lock(scheduler.lock);
        scheduler.mainWaits = true;
    }
    while (scheduler.liveThreads > 1)
        rt_park();
    std::lock_guard<std::mutex> lock(scheduler.lock);
    scheduler.mainWaits = false;
}

// Scheduler settings (std/thread.sqt): the number of worker OS threads that run green threads;
// preemption can be switched off at run time (the sysmon thread then sets no flag).
int64_t rt_cpu_count() { return (int64_t)std::max(1u, std::thread::hardware_concurrency()); }
void rt_set_max_running(int64_t n) { setWorkerLimit(*currentIsolate()->scheduler, n); }
int64_t rt_max_running() { return currentIsolate()->scheduler->workerLimit.load(); }
void rt_set_preemption(int64_t on) { saqut::rt::setRuntimePreemption(on != 0); }

} // extern "C"
} // namespace saqut::rt
