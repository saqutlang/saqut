// What the threads of a measured program have recorded together, and its report.
#pragma once

#include "runtime/lab/Recorder.h"

#include <cstdio>
#include <string>
#include <vector>

namespace saqut::rt::lab {

struct Entry {
    char kind; // 'u' user, 's' standard library, 'r' runtime operation, 'x' C function
    unsigned line;
    std::string file, name;
};

struct Program {
    Program(std::vector<Entry> entries, size_t functions, size_t limit);

    // Adds what `recorder` holds; `running`: the thread goes on, its current time is included.
    void add(const Recorder &recorder, bool running);

    std::vector<Entry> entries; // by number
    size_t functions;           // the first `functions` entries are saQut functions
    size_t limit;
    Tree tree;
    std::vector<uint64_t> totals; // calls of each function, over all threads
    std::vector<std::string> origins;
    std::vector<size_t> perOrigin; // how many threads
    Waits waits;
    Frequencies often;
    std::vector<RcKey> rcKeys;
    uint64_t folded = 0;
    size_t threads = 0;

  private:
    void merge(Node *into, const Node &from, const Recorder &recorder, uint64_t pending,
               uint64_t counted);
    uint32_t originNumber(const std::string &origin);
};

// `milliseconds`: of the whole run; `ticksPerMillisecond` converts the tree's times.
struct Session;
// Extern calls, counts of references and allocations (runtime/lab/FrequencyReport.cpp).
void writeFrequencies(std::FILE *out, const Program &program, uint64_t startTicks,
                      double ticksPerMillisecond);
void writeReport(std::FILE *out, Session &session, double milliseconds, double ticksPerMillisecond);
// Where `recorder` is: the call of its running operation, or else (the call is inside the standard
// library only) the definition of the innermost function of the program.
Site placeOf(Session &session, const Recorder &recorder);

} // namespace saqut::rt::lab
