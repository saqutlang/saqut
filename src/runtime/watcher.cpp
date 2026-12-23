// The descriptor watcher (watcher.h). Registration is one-shot and level-triggered: a descriptor
// that became ready before the registration reports at once, so no wakeup is lost. The watcher's
// lock is taken before a scheduler's lock, never the other way round.
#include "runtime/watcher.h"

#include "runtime/RuntimeFunctions.h"
#include "runtime/heap.h"
#include "runtime/scheduler.h"
#include "support/CompilerMutation.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <mutex>
#include <sys/epoll.h>
#include <thread>
#include <unistd.h>
#include <unordered_map>
#include <vector>

namespace saqut::rt {

namespace {

struct Waiter {
    Scheduler *scheduler;
    ThreadRef thread;
    IoDirection direction;
};

// Never destroyed, like the blocking pool: the watcher thread waits until the process ends.
struct Watcher {
    std::mutex mutex;
    int epoll = -1;
    pid_t owner = 0; // a forked child has no watcher thread and starts its own
    std::unordered_map<int, std::vector<Waiter>> waiting;                   // by descriptor
    std::unordered_map<int, std::pair<void (*)(int64_t), int64_t>> actions; // `watchOnce`
};
Watcher &watcher() {
    static Watcher *instance = new Watcher();
    return *instance;
}

uint32_t eventsOf(const std::vector<Waiter> &waiters) {
    uint32_t events = EPOLLONESHOT;
    for (const Waiter &waiter : waiters)
        events |= waiter.direction == IoDirection::Read ? EPOLLIN : EPOLLOUT;
    return events;
}

// A waiter whose thread died meanwhile (its record may run another thread by now) is skipped; the
// scheduler took it out of `pendingIo` when it retired it.
void wake(const Waiter &waiter, bool closed) {
    std::lock_guard<std::mutex> lock(waiter.scheduler->lock);
    GreenThread *thread = waiter.thread.thread;
    if (thread->id.load() != waiter.thread.id || !thread->waitingIo)
        return;
    thread->waitingIo = false;
    thread->ioClosed = closed;
    --waiter.scheduler->pendingIo;
    unparkLocked(*waiter.scheduler, waiter.thread);
}

// Under the watcher's lock: wakes the waiters that `events` concerns and arms what is left.
void dispatch(int descriptor, uint32_t events) {
    auto found = watcher().waiting.find(descriptor);
    if (found == watcher().waiting.end())
        return; // closed meanwhile
    std::vector<Waiter> left;
    bool broken = events & (EPOLLERR | EPOLLHUP);
    for (const Waiter &waiter : found->second) {
        uint32_t wanted = waiter.direction == IoDirection::Read ? EPOLLIN : EPOLLOUT;
        if (broken || (events & wanted))
            wake(waiter, false);
        else
            left.push_back(waiter);
    }
    if (left.empty()) {
        epoll_ctl(watcher().epoll, EPOLL_CTL_DEL, descriptor, nullptr);
        watcher().waiting.erase(found);
        return;
    }
    epoll_event event{eventsOf(left), {}};
    event.data.fd = descriptor;
    epoll_ctl(watcher().epoll, EPOLL_CTL_MOD, descriptor, &event);
    found->second = std::move(left);
}

void watcherThread(int epoll) {
    epoll_event events[64];
    std::vector<std::pair<void (*)(int64_t), int64_t>> due;
    for (;;) {
        int count = epoll_wait(epoll, events, 64, -1);
        if (count <= 0)
            continue; // EINTR
        {
            std::lock_guard<std::mutex> lock(watcher().mutex);
            for (int i = 0; i < count; ++i) {
                auto action = watcher().actions.find(events[i].data.fd);
                if (action == watcher().actions.end()) {
                    dispatch(events[i].data.fd, events[i].events);
                    continue;
                }
                epoll_ctl(epoll, EPOLL_CTL_DEL, events[i].data.fd, nullptr);
                due.push_back(action->second);
                watcher().actions.erase(action);
            }
        }
        for (auto [action, argument] : due) // outside the lock: an action may close descriptors
            action(argument);
        due.clear();
    }
}

// Under the watcher's lock. The epoll descriptor stays above 2: a program started with a closed
// standard stream must keep seeing it closed.
void startWatcher() {
    Watcher &state = watcher();
    if (state.epoll >= 0 && state.owner == getpid())
        return;
    int epoll = epoll_create1(EPOLL_CLOEXEC);
    if (epoll >= 0 && epoll <= 2) {
        int moved = fcntl(epoll, F_DUPFD_CLOEXEC, 3);
        close(epoll);
        epoll = moved;
    }
    if (epoll < 0) {
        std::fputs("fatal: cannot create the descriptor watcher\n", stderr);
        _exit(101);
    }
    state.epoll = epoll;
    state.owner = getpid();
    state.waiting.clear();
    state.actions.clear();
    std::thread(watcherThread, epoll).detach();
}

// Under the watcher's lock: adds the waiter and (re)arms the descriptor.
WaitResult enter(int descriptor, const Waiter &waiter) {
    startWatcher();
    auto [entry, added] = watcher().waiting.try_emplace(descriptor);
    entry->second.push_back(waiter);
    epoll_event event{eventsOf(entry->second), {}};
    event.data.fd = descriptor;
    // mutation 371: a second waiter does not arm the descriptor for its direction
    if (!added && compilerMutation() == 371)
        return WaitResult::Ready;
    if (epoll_ctl(watcher().epoll, added ? EPOLL_CTL_ADD : EPOLL_CTL_MOD, descriptor, &event) == 0)
        return WaitResult::Ready;
    WaitResult result = errno == EPERM ? WaitResult::NotPollable : WaitResult::Invalid;
    entry->second.pop_back();
    if (entry->second.empty())
        watcher().waiting.erase(entry);
    return result;
}

} // namespace

WaitResult waitForDescriptor(int descriptor, IoDirection direction) {
    WaitResult armed = armDescriptor(descriptor, direction);
    return armed == WaitResult::Ready ? awaitDescriptor() : armed;
}

WaitResult armDescriptor(int descriptor, IoDirection direction) {
    stackHeadroom();
    GreenThread *self = currentThread();
    Scheduler &scheduler = *self->isolate->scheduler;
    ThreadRef ref{self, self->id.load(std::memory_order_relaxed)};
    std::lock_guard<std::mutex> lock(watcher().mutex);
    {
        std::lock_guard<std::mutex> schedulerLock(scheduler.lock);
        self->waitingIo = true;
        self->ioClosed = false;
        // mutation 370: a wait for the outside does not count: "deadlock"
        if (compilerMutation() != 370)
            ++scheduler.pendingIo;
    }
    WaitResult entered = enter(descriptor, {&scheduler, ref, direction});
    if (entered != WaitResult::Ready) {
        std::lock_guard<std::mutex> schedulerLock(scheduler.lock);
        self->waitingIo = false;
        if (compilerMutation() != 370)
            --scheduler.pendingIo;
    }
    return entered;
}

WaitResult awaitDescriptor() {
    stackHeadroom();
    GreenThread *self = currentThread();
    Scheduler &scheduler = *self->isolate->scheduler;
    for (;;) {
        {
            std::lock_guard<std::mutex> lock(scheduler.lock);
            if (!self->waitingIo)
                return self->ioClosed ? WaitResult::Closed : WaitResult::Ready;
        }
        rt_park();
    }
}

bool watchOnce(int descriptor, void (*action)(int64_t), int64_t argument) {
    stackHeadroom();
    std::lock_guard<std::mutex> lock(watcher().mutex);
    startWatcher();
    epoll_event event{EPOLLIN | EPOLLONESHOT, {}};
    event.data.fd = descriptor;
    if (epoll_ctl(watcher().epoll, EPOLL_CTL_ADD, descriptor, &event) != 0)
        return false;
    watcher().actions[descriptor] = {action, argument};
    return true;
}

void wakeWaiters(int descriptor) {
    stackHeadroom();
    std::lock_guard<std::mutex> lock(watcher().mutex);
    auto found = watcher().waiting.find(descriptor);
    if (found == watcher().waiting.end())
        return;
    epoll_ctl(watcher().epoll, EPOLL_CTL_DEL, descriptor, nullptr);
    for (const Waiter &waiter : found->second)
        wake(waiter, false);
    watcher().waiting.erase(found);
}

void closeDescriptor(int descriptor) {
    stackHeadroom();
    std::lock_guard<std::mutex> lock(watcher().mutex);
    auto found = watcher().waiting.find(descriptor);
    if (found != watcher().waiting.end()) {
        epoll_ctl(watcher().epoll, EPOLL_CTL_DEL, descriptor, nullptr);
        if (compilerMutation() != 372) // mutation 372: a close leaves the waiters parked
            for (const Waiter &waiter : found->second)
                wake(waiter, true);
        watcher().waiting.erase(found);
    }
    close(descriptor);
}

} // namespace saqut::rt
