// How often the program does things (DECISIONS.md K-179): calls into C, counts of references and
// allocations. Each thread fills its own; they are added up when it ends.
#pragma once

#include "runtime/lab/Waits.h"

#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace saqut::rt::lab {

struct ExternCall {
    uint64_t start, duration; // ticks
    uint32_t number;          // of the C function
    Site site;
};

struct ExternTimes {
    uint64_t longest = 0;
    WaitTimes all; // calls, ticks and the places that called
};

struct Allocations {
    uint64_t times = 0, bytes = 0;
};

// One counter in the generated code: what it counts.
struct RcKey {
    std::string function, type;
    bool retain;
};
std::vector<RcKey> parseRcKeys(const char *table);

inline constexpr size_t kLastExterns = 30;

struct Frequencies {
    void prepare(size_t functions, size_t rcKeys, uint32_t firstExtern);
    void externCalled(const ExternCall &call);
    // `function`: its number, or anything larger: outside the program's functions.
    void allocated(uint32_t function, size_t bytes);
    void add(const Frequencies &other);
    // Around the C calls of a running thread: the report of a signal reads them meanwhile.
    mutable std::mutex lock;

    uint32_t firstExtern = UINT32_MAX; // the numbers from here on are C functions
    std::map<uint32_t, ExternTimes> externs;
    std::vector<ExternCall> last;         // the latest kLastExterns, in no order
    size_t oldest = 0;                    // where the next one goes when `last` is full
    std::vector<uint64_t> counted;        // one for each RcKey, written by the generated code
    std::vector<Allocations> perFunction; // the last one: outside the functions

  private:
    void keep(const ExternCall &call);
};

} // namespace saqut::rt::lab
