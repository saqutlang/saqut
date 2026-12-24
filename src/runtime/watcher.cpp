// The descriptor watcher (watcher.h). Registration is one-shot and level-triggered: a descriptor
// that became ready before the registration reports at once, so no wakeup is lost. The watcher's
// lock is taken before a scheduler's lock, never the other way round.
#include "runtime/watcher.h"
#include "runtime/terminal_mode.h"

#include "runtime/RuntimeFunctions.h"
#include "runtime/heap.h"
#include "runtime/scheduler.h"
#include "runtime/watcher_deadlines.h"
#include "support/CompilerMutation.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <mutex>
#include <sys/epoll.h>
#include <sys/eventfd.h>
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
    int64_t deadline; // kNoDeadline: none
    uint64_t ticket;  // tells this wait from every other one
};

// Never destroyed, like the blocking pool: the watcher thread waits until the process ends.
struct Watcher {
    std::mutex mutex;
    int epoll = -1;
    pid_t owner = 0; // a forked child has no watcher thread and starts its own
    std::unordered_map<int, std::vector<Waiter>> waiting;                   // by descriptor
    std::unordered_map<int, std::pair<void (*)(int64_t), int64_t>> actions; // `watchOnce`
    WatcherDeadlines deadlines; // of waits, and (descriptor -1) of `scheduleAt`
    struct Timer {
        int64_t deadline;
        void (*action)(int64_t);
        int64_t argument;
    };
    std::unordered_map<uint64_t, Timer> timers; // `scheduleAt`, by ticket
    int alarm = -1; // an eventfd: an earlier deadline than the one slept for has arrived
    int64_t sleepingUntil = kNoDeadline;
    uint64_t lastTicket = 0;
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
// scheduler took it out of `pendingIo` when it retired it. Under the watcher's lock.
void wake(const Waiter &waiter, WaitResult why) {
    if (waiter.deadline != kNoDeadline)
        watcher().deadlines.remove(waiter.deadline, waiter.ticket);
    std::lock_guard<std::mutex> lock(waiter.scheduler->lock);
    GreenThread *thread = waiter.thread.thread;
    if (thread->id.load() != waiter.thread.id || !thread->waitingIo)
        return;
    thread->waitingIo = false;
    thread->ioClosed = why == WaitResult::Closed;
    thread->ioTimedOut = why == WaitResult::TimedOut;
    --waiter.scheduler->pendingIo;
    unparkLocked(*waiter.scheduler, waiter.thread);
}

// Under the watcher's lock: arms the descriptor for the waiters it still has.
void rearm(std::unordered_map<int, std::vector<Waiter>>::iterator entry) {
    if (entry->second.empty()) {
        epoll_ctl(watcher().epoll, EPOLL_CTL_DEL, entry->first, nullptr);
        watcher().waiting.erase(entry);
        return;
    }
    epoll_event event{eventsOf(entry->second), {}};
    event.data.fd = entry->first;
    epoll_ctl(watcher().epoll, EPOLL_CTL_MOD, entry->first, &event);
}

using Actions = std::vector<std::pair<void (*)(int64_t), int64_t>>;

// Under the watcher's lock: ends the waits whose deadline has passed; the actions of the timers
// that are due are left in `actions`.
void expire(Actions &actions) {
    WatcherDeadlines::Due due;
    while (watcher().deadlines.takeDue(nowNanos(), due)) {
        if (due.descriptor < 0) {
            auto timer = watcher().timers.find(due.ticket);
            if (timer == watcher().timers.end())
                continue;
            actions.emplace_back(timer->second.action, timer->second.argument);
            watcher().timers.erase(timer);
            continue;
        }
        auto found = watcher().waiting.find(due.descriptor);
        if (found == watcher().waiting.end())
            continue;
        std::vector<Waiter> &waiters = found->second;
        for (auto at = waiters.begin(); at != waiters.end(); ++at) {
            if (at->ticket != due.ticket)
                continue;
            // mutation 802: a passed deadline looks like a ready descriptor
            wake(*at, compilerMutation() == 802 ? WaitResult::Ready : WaitResult::TimedOut);
            waiters.erase(at);
            rearm(found);
            break;
        }
    }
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
            wake(waiter, WaitResult::Ready);
        else
            left.push_back(waiter);
    }
    found->second = std::move(left);
    rearm(found);
}

void watcherThread(int epoll, int alarm) {
    epoll_event events[64];
    Actions due;
    for (;;) {
        int timeout;
        {
            std::lock_guard<std::mutex> lock(watcher().mutex);
            watcher().sleepingUntil = watcher().deadlines.earliest();
            timeout = watcher().deadlines.millisecondsUntilEarliest(nowNanos());
        }
        // mutation 800: the watcher sleeps past its deadlines
        if (compilerMutation() == 800)
            timeout = -1;
        int count = epoll_wait(epoll, events, 64, timeout);
        {
            std::lock_guard<std::mutex> lock(watcher().mutex);
            for (int i = 0; i < count; ++i) { // count < 0: EINTR
                if (events[i].data.fd == alarm) {
                    uint64_t rung;
                    ssize_t taken = read(alarm, &rung, sizeof rung);
                    (void)taken;
                    continue;
                }
                auto action = watcher().actions.find(events[i].data.fd);
                if (action == watcher().actions.end()) {
                    dispatch(events[i].data.fd, events[i].events);
                    continue;
                }
                epoll_ctl(epoll, EPOLL_CTL_DEL, events[i].data.fd, nullptr);
                due.push_back(action->second);
                watcher().actions.erase(action);
            }
            expire(due); // after the events: what is ready counts as ready
        }
        for (auto [action, argument] : due) // outside the lock: an action may close descriptors
            action(argument);
        due.clear();
    }
}

// The watcher's own descriptors stay above 2: a program started with a closed standard stream must
// keep seeing it closed.
int aboveStandardStreams(int descriptor) {
    if (descriptor < 0 || descriptor > 2)
        return descriptor;
    int moved = fcntl(descriptor, F_DUPFD_CLOEXEC, 3);
    close(descriptor);
    return moved;
}

// Under the watcher's lock.
void startWatcher() {
    Watcher &state = watcher();
    if (state.epoll >= 0 && state.owner == getpid())
        return;
    int epoll = aboveStandardStreams(epoll_create1(EPOLL_CLOEXEC));
    int alarm = aboveStandardStreams(eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK));
    epoll_event rings{EPOLLIN, {}};
    rings.data.fd = alarm;
    if (epoll < 0 || alarm < 0 || epoll_ctl(epoll, EPOLL_CTL_ADD, alarm, &rings) != 0) {
        std::fputs("fatal: cannot create the descriptor watcher\n", stderr);
        endProcess(101);
    }
    state.epoll = epoll;
    state.owner = getpid();
    state.waiting.clear();
    state.actions.clear();
    state.deadlines.clear();
    state.timers.clear();
    state.alarm = alarm;
    state.sleepingUntil = kNoDeadline;
    std::thread(watcherThread, epoll, alarm).detach();
}

// Under the watcher's lock. The watcher thread is told when it would sleep too long.
void addDeadline(int descriptor, int64_t deadline, uint64_t ticket) {
    if (deadline == kNoDeadline)
        return;
    watcher().deadlines.add(deadline, ticket, descriptor);
    // mutation 801: an earlier deadline does not wake the watcher
    if (deadline < watcher().sleepingUntil && compilerMutation() != 801) {
        watcher().sleepingUntil = deadline;
        uint64_t one = 1;
        ssize_t rung = write(watcher().alarm, &one, sizeof one);
        (void)rung; // a full counter rings already
    }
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
    if (epoll_ctl(watcher().epoll, added ? EPOLL_CTL_ADD : EPOLL_CTL_MOD, descriptor, &event) ==
        0) {
        addDeadline(descriptor, waiter.deadline, waiter.ticket);
        return WaitResult::Ready;
    }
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

WaitResult armDescriptor(int descriptor, IoDirection direction, int64_t deadline) {
    stackHeadroom();
    GreenThread *self = currentThread();
    Scheduler &scheduler = *self->isolate->scheduler;
    ThreadRef ref{self, self->id.load(std::memory_order_relaxed)};
    std::lock_guard<std::mutex> lock(watcher().mutex);
    {
        std::lock_guard<std::mutex> schedulerLock(scheduler.lock);
        self->waitingIo = true;
        self->ioClosed = false;
        self->ioTimedOut = false;
        // mutation 370: a wait for the outside does not count: "deadlock"
        if (compilerMutation() != 370)
            ++scheduler.pendingIo;
    }
    WaitResult entered =
        enter(descriptor, {&scheduler, ref, direction, deadline, ++watcher().lastTicket});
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
            if (!self->waitingIo) {
                if (self->ioTimedOut)
                    return WaitResult::TimedOut;
                return self->ioClosed ? WaitResult::Closed : WaitResult::Ready;
            }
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

uint64_t scheduleAt(int64_t deadline, void (*action)(int64_t), int64_t argument) {
    stackHeadroom();
    std::lock_guard<std::mutex> lock(watcher().mutex);
    startWatcher();
    uint64_t ticket = ++watcher().lastTicket;
    watcher().timers[ticket] = {deadline, action, argument};
    addDeadline(-1, deadline, ticket);
    return ticket;
}

void cancelScheduled(uint64_t ticket) {
    stackHeadroom();
    std::lock_guard<std::mutex> lock(watcher().mutex);
    auto timer = watcher().timers.find(ticket);
    if (timer == watcher().timers.end())
        return;
    watcher().deadlines.remove(timer->second.deadline, ticket);
    watcher().timers.erase(timer);
}

void wakeWaiters(int descriptor) {
    stackHeadroom();
    std::lock_guard<std::mutex> lock(watcher().mutex);
    auto found = watcher().waiting.find(descriptor);
    if (found == watcher().waiting.end())
        return;
    epoll_ctl(watcher().epoll, EPOLL_CTL_DEL, descriptor, nullptr);
    for (const Waiter &waiter : found->second)
        wake(waiter, WaitResult::Ready);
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
                wake(waiter, WaitResult::Closed);
        watcher().waiting.erase(found);
    }
    close(descriptor);
}

} // namespace saqut::rt
