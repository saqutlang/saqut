// See defer.h. The bodies are ordinary compiled functions, so calling them needs no unwinding.
#include "runtime/defer.h"

#include "runtime/RuntimeFunctions.h"
#include "runtime/config.h"
#include "runtime/heap.h"
#include "runtime/isolate.h"
#include "runtime/scheduler.h"
#include "runtime/terminal_mode.h"
#include "support/CompilerMutation.h"

#include <cstdio>

namespace saqut::rt {

namespace {

// The time the panic gave the `defer`s is over and one of them still waits. Its frames are left
// where they are, like every frame of a dead thread.
[[noreturn]] void giveUpWaiting(GreenThread *thread) {
    std::fflush(stdout);
    std::fprintf(
        stderr, "panic: a `defer` was still waiting %lld ms after the panic; the rest is skipped\n",
        static_cast<long long>(config::kPanicDeferMillis));
    std::fflush(stderr);
    thread->deferred.clear();
    if (!thread->panicEndsThread)
        endProcess(101);
    if (thread->blockedOn) // it was waiting to send
        channelAbandon(*thread->blockedOn, thread->blockedPlace);
    dropCallbackGroup(thread->isolate);
    abandonCurrentThread(true);
}

void sleepUntil(GreenThread *thread, int64_t wakeAtNanos) {
    thread->wakeAtNanos = wakeAtNanos;
    switchToScheduler(SwitchReason::Sleep);
}

} // namespace

void runPanicDeferred(int32_t code) {
    GreenThread *thread = currentThread();
    // mutation 1337: an overflow runs them too
    if (code == PANIC_STACK_OVERFLOW && compilerMutation() != 1337)
        thread->deferred.clear();
    if (thread->deferred.empty() || compilerMutation() == 1338) // 1338: a panic runs none
        return;
    if (thread->panicDeadline == 0)
        thread->panicDeadline = nowNanos() + config::kPanicDeferMillis * 1000000ll;
    poisonOwnHeld(*currentMemory()); // DECISIONS.md K-120/6
    // a panic inside a body comes here again, on top of it, and goes on with the rest
    while (!thread->deferred.empty()) {
        auto [function, environment] = thread->deferred.back();
        if (compilerMutation() != 1339) // mutation 1339: a panic in a body runs that body again
            thread->deferred.pop_back();
        function(environment);
        if (compilerMutation() == 1339)
            thread->deferred.pop_back();
    }
}

void parkForPeer() {
    GreenThread *self = currentThread();
    if (self->panicDeadline == 0 || compilerMutation() == 1340) // 1340: no limit
        return rt_park();
    // a sleeper, not a parked thread: this wait is no deadlock of the program
    while (!self->unparkToken.exchange(false)) {
        if (nowNanos() >= self->panicDeadline)
            giveUpWaiting(self);
        sleepUntil(self, nowNanos() + 1000000ll);
    }
}

void sleepWithinPanic(int64_t wakeAtNanos) {
    GreenThread *self = currentThread();
    if (self->panicDeadline == 0 || wakeAtNanos < self->panicDeadline || compilerMutation() == 1340)
        return sleepUntil(self, wakeAtNanos);
    sleepUntil(self, self->panicDeadline);
    giveUpWaiting(self);
}

extern "C" {

using namespace saqut::rt;

void rt_defer_push(RuntimeBound body) {
    stackHeadroom(); // the list may grow, and the thread must not die inside the allocator
    currentThread()->deferred.emplace_back(body.function, body.environment);
}

void rt_defer_pop() { currentThread()->deferred.pop_back(); }

} // extern "C"
} // namespace saqut::rt
