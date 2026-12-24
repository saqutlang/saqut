// The descriptor watcher (DECISIONS.md K-132): one OS thread on `epoll` for everything that has to
// wait until a descriptor is ready (pipes, terminal, sockets, pidfd). The waiting green thread
// parks, so no worker is busy. Regular files cannot be watched: they belong to the blocking pool.
#pragma once

#include <cstdint>

namespace saqut::rt {

enum class IoDirection : uint8_t { Read, Write };

enum class WaitResult : uint8_t {
    Ready,       // the operation may be tried (end of input and errors count as ready)
    NotPollable, // epoll refuses the descriptor: a regular file, /dev/null
    Invalid,     // not an open descriptor
    Closed,      // `closeDescriptor` ran while this thread waited
    TimedOut,    // the deadline of this wait passed first
};

inline constexpr int64_t kNoDeadline = INT64_MAX;

// Parks the running green thread until `descriptor` is ready. Every waiter of a ready descriptor
// wakes: with a blocking descriptor the caller makes sure that only one thread reads (or writes)
// it. The watcher never changes the flags of a descriptor.
WaitResult waitForDescriptor(int descriptor, IoDirection direction);

// The two halves of `waitForDescriptor`, for a caller that decides to wait under a lock of its own:
// register while holding it, release it, then park. A `wakeWaiters` in between is not lost.
// Unless `armDescriptor` returns `Ready` the thread is not registered and must not wait.
// `deadline` is a `nowNanos()` time after which the wait ends with `TimedOut`. Readiness, the
// deadline and a close are decided under one lock: a waiter is woken exactly once.
WaitResult armDescriptor(int descriptor, IoDirection direction, int64_t deadline = kNoDeadline);
WaitResult awaitDescriptor();

// Calls `action` once, on the watcher's OS thread, when `descriptor` can be read. No green thread
// waits for it, so it does not count for the deadlock check. False: it cannot be watched.
bool watchOnce(int descriptor, void (*action)(int64_t), int64_t argument);

// Calls `action` once, on the watcher's OS thread, when `deadline` (a `nowNanos()` time) passes.
// No green thread waits for it. The ticket cancels it; an action that has been taken already runs.
uint64_t scheduleAt(int64_t deadline, void (*action)(int64_t), int64_t argument);
void cancelScheduled(uint64_t ticket);

// Wakes the waiters as if the descriptor had become ready: what they wait for is in a buffer now.
void wakeWaiters(int descriptor);

// Wakes the waiters with `Closed` and closes the descriptor. A watched descriptor is closed this
// way only: epoll forgets a closed descriptor silently.
void closeDescriptor(int descriptor);

} // namespace saqut::rt
