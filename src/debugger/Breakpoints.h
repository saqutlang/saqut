// The code bytes the engine replaced. One site per address: several breakpoints and a step may
// want the same one. All functions need every thread of the debuggee stopped.
#pragma once

#include "debugger/TracedProcess.h"

#include <cstdint>
#include <map>
#include <set>

namespace saqut::debugger {

struct Site {
    uint8_t original = 0;
    std::set<int> breakpoints; // ids of the user's breakpoints at this address
    bool panic = false;        // the runtime's panic function
    bool step = false;         // wanted by the running step
    bool unused() const { return breakpoints.empty() && !panic && !step; }
};

class Breakpoints {
  public:
    explicit Breakpoints(TracedProcess &process) : process_(process) {}

    // The site at `address`, inserted on first use; null when the code cannot be written.
    Site *insert(uint64_t address);
    const Site *find(uint64_t address) const;
    void removeUser(int id);
    void clearStep();
    // Runs the replaced instruction of a stopped thread that stands on a site.
    void stepPast(pid_t thread);

  private:
    void removeUnused();

    TracedProcess &process_;
    std::map<uint64_t, Site> sites_;
};

} // namespace saqut::debugger
