// The sysmon thread (K-103, NEXT-MISSION C3.2): one helper OS thread for the process, started by the first spawn.
// Every config::kSysmonIntervalMillis it looks at each isolate; a green thread that has run longer than that while
// another one waits gets its preemption flag set (read at safepoints). It never touches anything else.
#include "runtime/config.h"
#include "runtime/cycles.h"
#include "runtime/isolate.h"

#include <atomic>
#include <ctime>
#include <thread>

namespace saqut::rt {

namespace {

int64_t nowNanos() {
    timespec spec;
    clock_gettime(CLOCK_MONOTONIC, &spec);
    return (int64_t)spec.tv_sec * 1000000000ll + spec.tv_nsec;
}

void sysmonMain() {
    for (;;) {
        timespec interval{0, (long)config::kSysmonIntervalMillis * 1000000L};
        nanosleep(&interval, nullptr);
        if (!runtimePreemptionOn()) continue; // setPreemption(false): cooperative scheduling only
        for (Isolate *isolate : isolatesSnapshot()) {
            GreenThread *current = isolate->current;
            if (!current || isolate->readyCount.load(std::memory_order_relaxed) == 0) continue;
            if (nowNanos() - isolate->sliceStartNanos < (int64_t)config::kSysmonIntervalMillis * 1000000ll) continue;
            __atomic_store_n(&current->preempt, (uint8_t)1, __ATOMIC_RELAXED);
        }
    }
}

} // namespace

void startSysmon() {
    static std::atomic<bool> started{false};
    if (started.exchange(true)) return;
    std::thread(sysmonMain).detach();
}

} // namespace saqut::rt
