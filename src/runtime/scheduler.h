// Internals of the green thread scheduler (docs/ADR.md ADR-9/8). Every worker OS thread runs a loop
// on its own stack; a green thread only ever switches to that loop, which queues, parks, puts to
// sleep or buries it after its context has been saved. So a thread is never visible to another
// worker while it still runs on its stack. `Scheduler::lock` guards everything here that is not
// atomic; it is never held across a context switch. With several workers each one also has its own
// run queue (`Worker::queueLock`, taken after `lock`, never before it), so that waking, parking and
// yielding need no shared lock (docs/research/scheduler-queues.md).
#pragma once

#include "runtime/isolate.h"

#include <condition_variable>
#include <thread>
#include <unordered_map>

namespace saqut::rt {

// Why a green thread switched to the loop: what the loop does with it.
enum class SwitchReason : uint8_t { Yield, Park, Sleep, Finish, ProgramEnd };

inline constexpr int kMaxWorkers = 256;
// How often in a row a worker runs the thread in its slot while others wait.
inline constexpr int kRunsFromNext = 32;

struct Worker {
    Isolate *isolate = nullptr;
    int index = 0;
    void *savedStackPointer = nullptr; // of the loop, while a green thread runs
    std::atomic<GreenThread *> current{nullptr};
    std::atomic<int64_t> sliceStartNanos{0}; // when `current` was switched in
    SwitchReason reason = SwitchReason::Yield;
    void *asanFakeStack = nullptr; // AddressSanitizer: the loop's fiber, and its stack
    void *tsanFiber = nullptr;     // ThreadSanitizer: the loop's (tsan.h)
    const void *stackBottom = nullptr;
    size_t stackSize = 0;
    // This worker's own ready threads. The running thread and the loop put threads in; this worker
    // and idle ones take them out. `queued` mirrors the size for those who only look.
    std::mutex queueLock;
    std::deque<GreenThread *> queue; // guarded by `queueLock`
    std::atomic<size_t> queued{0};
    bool onDuty = false; // counted in `Scheduler::busy` (guarded by the scheduler lock)
    uint64_t picks = 0;  // loop only: the shared queue and the own one take turns
    // The thread this worker runs next: who was woken by the running one waits here, so that two
    // threads that message each other stay on one processor. Written under `queueLock`.
    std::atomic<GreenThread *> next{nullptr};
    std::atomic<uint64_t> nextSequence{0}; // counts what was put into `next`
    int runsFromNext = 0;                  // in a row: the queue gets its turn after a few
    std::thread osThread;                  // not of the first worker
    // K-163: when the `extern` call this worker is inside began (0: none), and whether another
    // worker stands in for it
    std::atomic<int64_t> foreignSince{0};
    std::atomic<bool> stoodInFor{false};
};

struct Scheduler {
    Isolate *isolate = nullptr;
    std::mutex lock;
    std::condition_variable idle;     // a worker without work waits here
    std::condition_variable inactive; // a worker beyond `workerLimit` waits here
    std::deque<GreenThread *> ready;
    std::atomic<size_t> readyCount{0};   // mirror of ready.size()
    std::vector<GreenThread *> sleepers; // a heap, the earliest first
    std::atomic<int64_t> earliestWake{INT64_MAX};
    std::unordered_map<int64_t, GreenThread *> live; // the threads that have not ended, by number
    int64_t nextId = 1;
    std::atomic<int64_t> liveThreads{0};
    int64_t callbackThreads = 0; // live ones: a program that waits for one is not deadlocked
    int64_t pendingBlocking = 0; // blocking calls handed to the pool and not yet completed
    int64_t pendingIo = 0;       // threads that wait for a descriptor (watcher.cpp)
    int busy = 0; // workers that run threads and have not come back for more under the lock
    // Sequentially consistent, as are the queue sizes and slots: whoever queues a thread then looks
    // at these, a worker going to sleep writes these and then looks at the queues, so one of the
    // two sees the other.
    std::atomic<int> sleeping{0};  // workers that wait on `idle`
    uint64_t stamp = 0;            // source of GreenThread::readyStamp
    std::atomic<int> spinning{0};  // workers that watch for work without sleeping (at most 1)
    std::atomic<bool> stop{false}; // the first thread returned
    // `setMaxRunning`, SAQUT_WORKERS or the processors of the process; more than one only takes
    // effect once a language thread exists (`parallel`)
    std::atomic<int> workerLimit{1};
    std::atomic<int> blockedInForeign{0}; // workers in a long C call, each with a stand-in (K-163)
    std::atomic<bool> parallel{false};
    // `usableWorkers() > 1`, kept here: every wake-up and switch asks
    std::atomic<bool> ownQueues{false};
    bool pinned = false; // SAQUT_SCHED_SEED and measurement modes: one worker, whatever is set
    // the workers for those who must not take the lock (the spinning one)
    std::atomic<Worker *> slots[kMaxWorkers] = {};
    std::atomic<int> started{0};
    bool mainWaits = false; // `main` returned and is parked until the other threads are done
    // A program with `extern` blocks (K-172): `main` runs on the first worker, which is the main OS
    // thread of the process, and that worker runs nothing else. `main` is then never in the ready
    // queues: when it can run it waits in `mainReady` (scheduler lock), its worker on `mainIdle`.
    bool reserveMain = false;
    std::atomic<GreenThread *> mainReady{nullptr};
    std::condition_variable mainIdle;
    std::vector<std::unique_ptr<Worker>> workers;
};

// `main` has its worker to itself. Without a language thread there is one worker anyway, and
// with a pinned scheduler (one worker, whatever is set) everything runs on it.
inline bool mainReserved(const Scheduler &scheduler) {
    return scheduler.reserveMain && scheduler.parallel.load(std::memory_order_relaxed) &&
           !scheduler.pinned;
}
inline bool isMainThread(const GreenThread *thread) {
    return thread->id.load(std::memory_order_relaxed) == 1;
}
// `main` with a worker of its own, or anything running on that worker: neither goes into or comes
// from the queues of single workers.
inline bool keptApart(const Scheduler &scheduler, const GreenThread *thread, const Worker &worker) {
    return mainReserved(scheduler) && (worker.index == 0 || isMainThread(thread));
}

int64_t nowNanos();
// A sleeping thread's time has come. It is in no run queue until a worker takes the lock, so who
// decides without the lock whether to give up the processor has to ask. The clock is read only
// while somebody sleeps.
inline bool sleeperDue(const Scheduler &scheduler) {
    int64_t due = scheduler.earliestWake.load(std::memory_order_relaxed);
    return due != INT64_MAX && due <= nowNanos();
}
// The worker whose loop runs on the calling OS thread (null: none). Not to be kept across a switch.
void setWorkerOfThisOsThread(Worker *worker);
Worker *workerOfThisOsThread();
void startSysmon();
// What `print` left in the buffer of standard output (ffi_output.cpp): a worker that is about to
// wait sends it, or a program killed while it waits would lose it. Neither call blocks on a lock or
// a full pipe; the second writes, so not under the scheduler lock.
bool idleOutputPending();
void flushIdleOutput();

// Context switch (context.cpp): saves the registers on the running stack and its pointer in
// `*save`, then continues on the stack `*load` points to.
void contextSwitch(void **save, void **load);
void contextPrepare(GreenThread *thread, void (*entry)(GreenThread *));

// The running green thread switches to its worker's loop; returns when it is picked again,
// possibly on another worker.
void switchToScheduler(SwitchReason reason);
void workerLoop(Worker *worker);

// The own queue of a worker (runtime/localqueue.cpp): no scheduler lock needed, except where said.
inline bool hasOwnQueues(const Scheduler &scheduler) { // several workers
    return scheduler.ownQueues.load(std::memory_order_relaxed);
}
void queueLocal(Worker &worker, GreenThread *thread);
// Into the slot if it is empty, else at the end of the queue.
void queueWoken(Worker &worker, GreenThread *thread);
GreenThread *takeLocalQueue(Worker &worker);
// Without the lock: takes it when a sleeping worker has to be woken.
void wakeForLocalWork(Scheduler &scheduler);
// Without the lock: the next thread from the own slot or queue when nothing shared is due; null:
// the loop has to look under the lock.
GreenThread *takeOwn(Scheduler &scheduler, Worker &worker);
// Without the lock: does what a thread that yielded or parked asked for, when it touches nothing
// shared. False: not such a case.
bool settleOwn(Scheduler &scheduler, Worker &worker, GreenThread *thread);

// The rest needs `scheduler.lock`.
// The run queues and the slots (runtime/runqueue.cpp).
void countReady(Scheduler &scheduler);
void queueReady(Scheduler &scheduler, GreenThread *thread);
// A slot or an own queue of any worker holds a thread.
bool anyQueued(const Scheduler &scheduler);
void wakeWorker(Scheduler &scheduler);
void moveNextToQueue(Scheduler &scheduler, Worker &worker);
// Slot and own queue go to the shared queue: the worker stops, or there is one worker only.
void flushLocal(Scheduler &scheduler, Worker &worker);
// From the worker's slot, the queues of its own or the shared one, or another worker's queue;
// null: nothing to do.
GreenThread *takeWork(Scheduler &scheduler, Worker &worker);
// Without the lock: a worker whose slot holds a thread that waits too long (null: none).
Worker *spinForWork(Scheduler &scheduler, const Worker &self, uint64_t &sequence);
// `waker`: the worker whose running thread did the waking (null: nobody's).
void makeReady(Scheduler &scheduler, GreenThread *thread, Worker *waker = nullptr);
void releaseBaton(Scheduler &scheduler, GreenThread *thread);
void forgetSleeper(Scheduler &scheduler, GreenThread *thread);
void unparkLocked(Scheduler &scheduler, ThreadRef thread, Worker *waker = nullptr);
void configureWorkers(Scheduler &scheduler);
int usableWorkers(const Scheduler &scheduler);
// The first language thread: the other workers start.
void becomeParallel(Scheduler &scheduler);
void startWorkers(Scheduler &scheduler);
void setWorkerLimit(Scheduler &scheduler, int64_t limit);
// The C call of `worker` has lasted too long: one worker more may run. Under `scheduler.lock`.
void standInFor(Scheduler &scheduler, Worker &worker);
// The call is over: the surplus worker stops at its next safepoint and sleeps until it is needed.
void standInEnds(Scheduler &scheduler, Worker &worker);
// Removes `thread` from the live ones: joiners and a waiting `main` wake up.
void retireThread(Scheduler &scheduler, GreenThread *thread);

} // namespace saqut::rt
