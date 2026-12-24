// The sysmon thread (K-103, NEXT-MISSION C3.2): one helper OS thread for the process, started by
// the first spawn. Every config::kSysmonIntervalMillis it looks at each worker; a green thread that
// has run longer than that while another one waits gets its preemption flag set (read at
// safepoints). It never touches anything else.
#include "runtime/config.h"
#include "runtime/cycles.h"
#include "runtime/scheduler.h"

#include <atomic>
#include <ctime>
#include <thread>

namespace saqut::rt {

namespace {

void sysmonMain() {
    for (;;) {
        timespec interval{0, (long)config::kSysmonIntervalMillis * 1000000L};
        nanosleep(&interval, nullptr);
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
