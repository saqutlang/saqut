// What the lab runtime keeps for the whole measured program (runtime/lab/Threads.cpp).
#pragma once

#include "runtime/isolate.h"
#include "runtime/lab/Program.h"
#include "runtime/lab/Scheduling.h"

#include <deque>
#include <mutex>
#include <set>
#include <string>
#include <unistd.h>
#include <unordered_set>

namespace saqut::rt::lab {

// What one OS thread has seen. Its lock is taken by that thread and, at the end, by the report.
struct Shard {
    std::mutex lock;
    WaitShard waits;
    WorkerStats worker;
    Frequencies recent; // only for the live pictures: the latest calls into C
    std::atomic<uint64_t> allocations{0}, allocatedBytes{0};
};

struct Session {
    std::mutex lock; // the trees, the recorders, new objects and the list of shards
    Program program;
    std::unordered_set<Recorder *> running;
    std::deque<Shard> shards;             // never removed: a thread may still write to its own
    std::vector<std::string> definitions; // "file:line\tfunction" of each function, as a site
    std::string output;
    std::string findings; // of the compiler (lab/Findings.h), the last part of the report
    pid_t owner = getpid();
    uint64_t startTicks = ticks();
    double startMilliseconds = 0;
    bool written = false;
    bool live = false;                 // pictures are written while the program runs
    std::mutex combinedLock;           // for the next: it is filled while `lock` is held as well
    std::set<std::string> combined;    // sites joined from a definition and a library line
    uint32_t firstExtern = UINT32_MAX; // the numbers from here on are C functions
};

// Null until `rt_lab_start`. Never destroyed: other threads may still run while the process exits.
extern Session *gSession;

// The shard of the calling OS thread.
Shard &shardHere();
double monotonicMilliseconds();
uint32_t firstExtern(const std::vector<Entry> &entries);

template <typename T> T &slot(GreenThread *thread, size_t offset) {
    return *reinterpret_cast<T *>(reinterpret_cast<char *>(thread) + offset);
}

// The innermost function `recorder` is in: of the program only (`own`) or any; its number, or
// kRootNumber.
uint32_t functionOf(const Recorder &recorder, bool own);

} // namespace saqut::rt::lab
