#include "runtime/blocking.h"

#include "runtime/config.h"
#include "runtime/scheduler.h"

#include <condition_variable>
#include <ctime>
#include <deque>
#include <mutex>
#include <thread>

namespace saqut::rt {

namespace {

struct Job {
    Scheduler *scheduler;
    ThreadRef thread;
    int64_t milliseconds;
};

// Never destroyed: a pool thread may still wait on the condition variable when the process exits,
// and destroying a condition variable with a waiter blocks.
struct Pool {
    std::mutex mutex;
    std::condition_variable jobAvailable;
    std::deque<Job> jobs;
    size_t started = 0;
};
Pool &pool() {
    static Pool *instance = new Pool();
    return *instance;
}

void poolThread() {
    for (;;) {
        Job job;
        {
            std::unique_lock<std::mutex> lock(pool().mutex);
            pool().jobAvailable.wait(lock, [] { return !pool().jobs.empty(); });
            job = pool().jobs.front();
            pool().jobs.pop_front();
        }
        timespec duration{(time_t)(job.milliseconds / 1000),
                          (long)(job.milliseconds % 1000) * 1000000L};
        nanosleep(&duration, nullptr); // the call that blocks
        std::lock_guard<std::mutex> lock(job.scheduler->lock);
        // one critical section: the deadlock check never sees the call gone and the thread not
        // ready
        --job.scheduler->pendingBlocking;
        if (job.thread.thread->id.load() == job.thread.id)
            job.thread.thread->blockingDone = true;
        unparkLocked(*job.scheduler, job.thread);
    }
}

} // namespace

void blockingSubmit(ThreadRef thread, int64_t milliseconds) {
    Scheduler *scheduler = thread.thread->isolate->scheduler;
    std::lock_guard<std::mutex> lock(pool().mutex);
    for (; pool().started < config::kBlockingPoolThreads; ++pool().started)
        std::thread(poolThread).detach();
    pool().jobs.push_back({scheduler, thread, milliseconds});
    pool().jobAvailable.notify_one();
}

} // namespace saqut::rt
