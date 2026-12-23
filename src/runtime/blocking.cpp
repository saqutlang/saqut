// The pool behind blocking.h: kBlockingPoolThreads detached threads and one queue without a limit.
#include "runtime/blocking.h"
#include "runtime/RuntimeFunctions.h"

#include "runtime/config.h"
#include "runtime/heap.h"
#include "runtime/isolate.h"
#include "runtime/rt.h"
#include "runtime/scheduler.h"
#include "support/CompilerMutation.h"

#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

namespace saqut::rt {

namespace {

struct Job {
    Scheduler *scheduler;
    ThreadRef thread;
    std::shared_ptr<BlockingJob> work;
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
        job.work->run();
        std::lock_guard<std::mutex> lock(job.scheduler->lock);
        // one critical section: the deadlock check never sees the call gone and the thread not
        // ready
        --job.scheduler->pendingBlocking;
        if (job.thread.thread->id.load() == job.thread.id)
            job.thread.thread->blockingDone = true;
        unparkLocked(*job.scheduler, job.thread);
    }
}

void submit(Scheduler &scheduler, ThreadRef thread, const std::shared_ptr<BlockingJob> &work) {
    std::lock_guard<std::mutex> lock(pool().mutex);
    for (; pool().started < config::kBlockingPoolThreads; ++pool().started)
        std::thread(poolThread).detach();
    pool().jobs.push_back({&scheduler, thread, work});
    pool().jobAvailable.notify_one();
}

} // namespace

void runBlocking(const std::shared_ptr<BlockingJob> &job) {
    stackHeadroom();
    if (compilerMutation() == 342) // mutation 342: the call blocks the worker itself
        return job->run();
    GreenThread *self = currentThread();
    Scheduler &scheduler = *self->isolate->scheduler;
    {
        std::lock_guard<std::mutex> lock(scheduler.lock);
        ++scheduler.pendingBlocking;
        self->blockingDone = false;
    }
    submit(scheduler, currentRef(), job);
    for (;;) {
        {
            std::lock_guard<std::mutex> lock(scheduler.lock);
            if (self->blockingDone)
                return;
        }
        rt_park();
    }
}

} // namespace saqut::rt
