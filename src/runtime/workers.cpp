// The worker OS threads (docs/ADR.md ADR-9/8): how many there are, when they start and how the
// limit changes while the program runs. A program without a language thread stays on one.
#include "runtime/cycles.h"
#include "runtime/lab/Hooks.h"
#include "runtime/scheduler.h"
#ifdef SAQUT_EXPERIMENT
#include "runtime/Experiment.h"
#endif

#include <algorithm>
#include <cstdlib>
#include <sched.h>

namespace saqut::rt {

namespace {

// Under the lock, after `usableWorkers` may have grown or shrunk: starts, stops and wakes workers.
void applyWorkerCount(Scheduler &scheduler) {
    scheduler.ownQueues.store(usableWorkers(scheduler) > 1);
    if (!scheduler.parallel)
        return;
    startWorkers(scheduler);
    for (const auto &worker : scheduler.workers) // the surplus ones stop at their next safepoint
        if (worker->index >= usableWorkers(scheduler))
            if (GreenThread *running = worker->current.load(std::memory_order_relaxed))
                __atomic_store_n(&running->preempt, (uint8_t)1, __ATOMIC_RELAXED);
    scheduler.idle.notify_all();
    scheduler.inactive.notify_all();
}

int clampWorkers(int64_t count) { return (int)std::clamp<int64_t>(count, 1, kMaxWorkers); }

// SAQUT_WORKERS=n (tests, benches), else the processors the process may run on.
int initialWorkers() {
    if (const char *text = std::getenv("SAQUT_WORKERS"))
        return clampWorkers(std::strtoll(text, nullptr, 10));
    cpu_set_t set;
    if (sched_getaffinity(0, sizeof set, &set) != 0)
        return 1;
    return clampWorkers(CPU_COUNT(&set));
}

void workerThread(Worker *worker) {
    installAlternateStack();
    workerLoop(worker);
    restoreAlternateStack();
}

} // namespace

void configureWorkers(Scheduler &scheduler) {
    scheduler.workerLimit = initialWorkers();
    // a seed picks the order of one worker; the experiment's counters are not made for more
    scheduler.pinned = std::getenv("SAQUT_SCHED_SEED") != nullptr;
#ifdef SAQUT_EXPERIMENT
    scheduler.pinned = scheduler.pinned || experiment::state().special;
#endif
}

int usableWorkers(const Scheduler &scheduler) {
    if (!scheduler.parallel || scheduler.pinned)
        return 1;
    // `main`'s own worker comes on top: the limit is for the threads beside it
    return std::min(scheduler.workerLimit.load(std::memory_order_relaxed) +
                        scheduler.blockedInForeign.load(std::memory_order_relaxed) +
                        (scheduler.reserveMain ? 1 : 0),
                    kMaxWorkers);
}

void startWorkers(Scheduler &scheduler) {
    while ((int)scheduler.workers.size() < usableWorkers(scheduler) && !scheduler.stop) {
        auto worker = std::make_unique<Worker>();
        worker->isolate = scheduler.isolate;
        worker->index = (int)scheduler.workers.size();
        Worker *raw = worker.get();
        scheduler.workers.push_back(std::move(worker));
        scheduler.slots[raw->index].store(raw, std::memory_order_relaxed);
        scheduler.started.store(raw->index + 1, std::memory_order_release);
        raw->osThread = std::thread(workerThread, raw);
    }
}

void becomeParallel(Scheduler &scheduler) {
    if (scheduler.parallel)
        return;
    scheduler.parallel = true;
    scheduler.ownQueues.store(usableWorkers(scheduler) > 1);
    if (mainReserved(scheduler)) { // `main` may be waiting for its turn: it gets its own place
        auto &ready = scheduler.ready;
        auto main = std::find_if(ready.begin(), ready.end(), isMainThread);
        if (main != ready.end()) {
            scheduler.mainReady.store(*main);
            ready.erase(main);
            countReady(scheduler);
        }
    }
    startWorkers(scheduler);
}

void setWorkerLimit(Scheduler &scheduler, int64_t limit) {
    stackHeadroom();
    std::lock_guard<std::mutex> lock(scheduler.lock);
    scheduler.workerLimit = clampWorkers(limit);
    applyWorkerCount(scheduler);
}

void standInFor(Scheduler &scheduler, Worker &worker) {
    worker.stoodInFor.store(true);
    // the call may have returned meanwhile; it then has not seen the flag
    if (worker.foreignSince.load() == 0) {
        worker.stoodInFor.store(false);
        return;
    }
    ++scheduler.blockedInForeign;
    SAQUT_LAB_HOOK(standInStarted(scheduler.blockedInForeign.load()));
    applyWorkerCount(scheduler);
}

void standInEnds(Scheduler &scheduler, Worker &worker) {
    std::lock_guard<std::mutex> lock(scheduler.lock);
    if (!worker.stoodInFor.exchange(false))
        return;
    --scheduler.blockedInForeign;
    applyWorkerCount(scheduler);
}

} // namespace saqut::rt
