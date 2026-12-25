// The sysmon thread (K-103, NEXT-MISSION C3.2): one helper OS thread for the process, started by
// the first spawn. Every config::kSysmonIntervalMillis it looks at each worker; a green thread that
// has run longer than that while another one waits gets its preemption flag set (read at
// safepoints). It never touches anything else.
#include "runtime/config.h"
#include "runtime/cycles.h"
#include "runtime/scheduler.h"
#include "support/CompilerMutation.h"

#include <atomic>
#include <ctime>
#include <thread>

namespace saqut::rt {

namespace {

// A worker that has been inside one C call for more than an interval cannot run anything else:
// another OS thread runs what waits (DECISIONS.md K-163). Short calls, however many, start none.
void standInForLongCalls(Isolate &isolate) {
    Scheduler &scheduler = *isolate.scheduler;
    std::lock_guard<std::mutex> lock(scheduler.lock);
    int64_t now = nowNanos();
    size_t count = scheduler.workers.size(); // the stand-ins join the end
    // `main`'s own worker has nothing waiting behind it: no stand-in for its calls
    for (size_t i = mainReserved(scheduler) ? 1 : 0; i < count; ++i) {
        Worker &worker = *scheduler.workers[i];
        int64_t since = worker.foreignSince.load();
        // mutation 1086: a long C call keeps its worker for itself
        if (since != 0 && !worker.stoodInFor.load() &&
            now - since >= (int64_t)config::kSysmonIntervalMillis * 1000000ll &&
            compilerMutation() != 1086)
            standInFor(scheduler, worker);
    }
}

void sysmonMain() {
    for (;;) {
        timespec interval{0, (long)config::kSysmonIntervalMillis * 1000000L};
        nanosleep(&interval, nullptr);
        forEachIsolate(standInForLongCalls);
        if (!runtimePreemptionOn())
            continue; // setPreemption(false): cooperative scheduling only
        forEachIsolate([](Isolate &isolate) {
            Scheduler &scheduler = *isolate.scheduler;
            std::lock_guard<std::mutex> lock(scheduler.lock);
            int64_t now = nowNanos();
            bool waiting = scheduler.readyCount.load() != 0 || scheduler.earliestWake.load() <= now;
            for (const auto &worker : scheduler.workers)
                waiting = waiting || worker->queued.load() != 0;
            for (const auto &worker : scheduler.workers) {
                GreenThread *current = worker->current.load(std::memory_order_relaxed);
                if (mainReserved(scheduler) && worker->index == 0 && current &&
                    isMainThread(current))
                    continue;
                if (!current || (!waiting && !worker->next.load(std::memory_order_relaxed)))
                    continue;
                if (now - worker->sliceStartNanos.load(std::memory_order_relaxed) <
                    (int64_t)config::kSysmonIntervalMillis * 1000000ll)
                    continue;
                __atomic_store_n(&current->preempt, (uint8_t)1, __ATOMIC_RELAXED);
            }
        });
    }
}

} // namespace

void startSysmon() {
    static std::atomic<bool> started{false};
    if (started.exchange(true))
        return;
    std::thread(sysmonMain).detach();
}

} // namespace saqut::rt
