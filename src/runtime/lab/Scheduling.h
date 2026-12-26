// How the green threads were scheduled (DECISIONS.md K-179): how long ready ones waited for a
// processor, what the workers did meanwhile and who kept one longest. Bounded in memory.
#pragma once

#include "runtime/lab/Waits.h"

#include <cstdint>
#include <cstdio>
#include <deque>
#include <vector>

namespace saqut::rt::lab {

// Durations in buckets that grow by a quarter of a power of two: no single one is kept.
struct Durations {
    static constexpr size_t kBuckets = 256;
    uint64_t buckets[kBuckets] = {};
    uint64_t times = 0, total = 0, longest = 0;
    void add(uint64_t duration);
    void add(const Durations &other);
    // An upper bound of the duration below which `share` (0..1) of them are.
    uint64_t percentile(double share) const;
};

struct Run {
    uint64_t duration;
    Site place; // the function it gave the processor up in
};
inline constexpr size_t kLongestRuns = 10;

// Of one worker: written by its OS thread only.
struct WorkerStats {
    int index = -1;        // -1: the OS thread is not a worker
    bool reserved = false; // `main`'s own: it has nothing to run besides
    bool idle = false;     // between two runs, and counted as such
    uint64_t started = 0, runStart = 0, running = 0, surplus = 0, surplusSince = 0;
    uint64_t idleWhileReady = 0, backlogSeen = 0;
    uint64_t migrations = 0, steals = 0, preemptions = 0;
    Durations readyWaits;
    std::vector<Run> longest; // a heap with the shortest first
    void ran(Run run);
};

// The time during which at least one ready thread waited for a processor.
class Backlog {
  public:
    void readied();
    void taken();
    uint64_t total(); // ticks so far

  private:
    void lock();
    void unlock();
    std::atomic_flag busy_ = ATOMIC_FLAG_INIT;
    uint64_t ready_ = 0, since_ = 0, total_ = 0;
};
Backlog &backlog();

// Extern calls that took so long that another OS thread was let run.
struct StandIns {
    std::atomic<uint64_t> times{0}, mostAtOnce{0};
};
StandIns &standIns();

struct Session;
// The share of the run during which ready threads waited, then the workers and the longest runs.
void writeSchedulingSummary(std::FILE *out, uint64_t runTicks);
void writeScheduling(std::FILE *out, Session &session, double ticksPerMillisecond);

} // namespace saqut::rt::lab
