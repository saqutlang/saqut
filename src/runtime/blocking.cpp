#include "runtime/blocking.h"

#include "runtime/config.h"

#include <condition_variable>
#include <ctime>
#include <deque>
#include <mutex>
#include <sys/eventfd.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace saqut::rt {

namespace {

struct Job {
    Isolate *isolate;
    int64_t thread;
    int64_t milliseconds;
};

struct Completion {
    Isolate *isolate;
    int64_t thread;
};

// Never destroyed: a pool thread may still wait on the condition variable when the process exits, and
// destroying a condition variable with a waiter blocks.
struct Pool {
    std::mutex mutex;
    std::condition_variable jobAvailable;
    std::deque<Job> jobs;
    std::vector<Completion> completions;
    size_t started = 0;
};
Pool &pool() {
    static Pool *instance = new Pool();
    return *instance;
}

void worker() {
    for (;;) {
        Job job;
        {
            std::unique_lock<std::mutex> lock(pool().mutex);
            pool().jobAvailable.wait(lock, [] { return !pool().jobs.empty(); });
            job = pool().jobs.front();
            pool().jobs.pop_front();
        }
        timespec duration{(time_t)(job.milliseconds / 1000), (long)(job.milliseconds % 1000) * 1000000L};
        nanosleep(&duration, nullptr); // the call that blocks
        {
            std::lock_guard<std::mutex> lock(pool().mutex);
            pool().completions.push_back({job.isolate, job.thread});
        }
        uint64_t one = 1;
        ssize_t ignored = write(job.isolate->wakeFd, &one, sizeof one);
        (void)ignored;
    }
}

} // namespace

int blockingMakeWakeFd() { return eventfd(0, EFD_CLOEXEC); }

void blockingSubmit(Isolate *isolate, int64_t thread, int64_t milliseconds) {
    std::lock_guard<std::mutex> lock(pool().mutex);
    for (; pool().started < config::kBlockingPoolThreads; ++pool().started) std::thread(worker).detach();
    pool().jobs.push_back({isolate, thread, milliseconds});
    pool().jobAvailable.notify_one();
}

void blockingDrainCompletions(Isolate *isolate, const std::function<void(int64_t)> &wake) {
    std::vector<Completion> mine;
    {
        std::lock_guard<std::mutex> lock(pool().mutex);
        auto &completions = pool().completions;
        for (size_t i = 0; i < completions.size();) {
            if (completions[i].isolate == isolate) {
                mine.push_back(completions[i]);
                completions.erase(completions.begin() + (long)i);
            } else {
                ++i;
            }
        }
    }
    if (mine.empty()) return;
    uint64_t counter;
    ssize_t ignored = read(isolate->wakeFd, &counter, sizeof counter); // reset the eventfd
    (void)ignored;
    for (const Completion &done : mine) {
        --isolate->pendingBlocking;
        wake(done.thread);
    }
}

} // namespace saqut::rt
