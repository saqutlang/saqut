// The switch to the big stack (foreign_stack.h). The worker loop is suspended while a green thread
// runs, so everything below its saved stack pointer is free. Nothing moves a thread while C runs:
// preemption is a flag that only generated code reads, and `currentThread()` (the stack pointer
// masked) is meaningless here, so nothing on this side may ask for it.
#include "runtime/foreign_stack.h"

#include "runtime/scheduler.h"

#ifdef SAQUT_ASAN_BUILD
#include <sanitizer/common_interface_defs.h>
#endif

namespace saqut::rt {

namespace {

// Room between the loop's saved frame and the first frame on top of it.
constexpr uintptr_t kForeignStackGap = 512;

struct Switched {
    void (*function)(void *);
    void *argument;
    const void *greenBottom = nullptr; // AddressSanitizer: the stack to come back to
    size_t greenSize = 0;
};

void enter(void *raw) {
    auto *call = static_cast<Switched *>(raw);
#ifdef SAQUT_ASAN_BUILD
    __sanitizer_finish_switch_fiber(nullptr, &call->greenBottom, &call->greenSize);
#endif
    call->function(call->argument);
#ifdef SAQUT_ASAN_BUILD
    __sanitizer_start_switch_fiber(nullptr, call->greenBottom, call->greenSize);
#endif
}

// What this worker was going to run next goes to the shared queue: a long C call must not keep
// other threads waiting for this worker.
void handOverQueuedThreads(GreenThread &self) {
    Scheduler &scheduler = *self.isolate->scheduler;
    Worker &worker = *self.worker;
    if (!hasOwnQueues(scheduler) || (!worker.next.load(std::memory_order_relaxed) &&
                                     worker.queued.load(std::memory_order_relaxed) == 0))
        return;
    std::lock_guard<std::mutex> lock(scheduler.lock);
    flushLocal(scheduler, worker);
}

} // namespace

void runOnForeignStack(void (*function)(void *), void *argument) {
    GreenThread *self = currentThread();
    handOverQueuedThreads(*self);
    Worker &worker = *self->worker;
    uintptr_t top = (reinterpret_cast<uintptr_t>(worker.savedStackPointer) - kForeignStackGap) &
                    ~static_cast<uintptr_t>(15);
    Switched call{function, argument};
#ifdef SAQUT_ASAN_BUILD
    void *fakeStack = nullptr;
    __sanitizer_start_switch_fiber(&fakeStack, worker.stackBottom, worker.stackSize);
#endif
    Scheduler &scheduler = *self->isolate->scheduler;
    worker.foreignSince.store(nowNanos()); // the sysmon thread watches how long this takes
    callOnStack(reinterpret_cast<void *>(top), enter, &call);
    worker.foreignSince.store(0);
    if (worker.stoodInFor.load())
        standInEnds(scheduler, worker);
#ifdef SAQUT_ASAN_BUILD
    __sanitizer_finish_switch_fiber(fakeStack, nullptr, nullptr);
#endif
}

} // namespace saqut::rt
