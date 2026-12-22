// Reading the runtime's own structures in the debuggee (the same binary as this one, so offsets
// are `offsetof`): green threads, their saved context, and the memory counters. Everything read is
// treated as possibly broken.
#pragma once

#include "debugger/ArchX86.h"
#include "debugger/TracedProcess.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace saqut::debugger {

struct RemoteThread {
    uint64_t record = 0; // address of its `GreenThread`
    uint64_t id = 0;
    uint8_t state = 0;  // rt::ThreadState
    uint64_t entry = 0; // the spawned function; 0 for main
    uint64_t savedStackPointer = 0;
    uint64_t stackLow = 0, stackTop = 0;
    uint64_t guardLow = 0, guardHigh = 0;
};

class RemoteRuntime {
  public:
    RemoteRuntime(const TracedProcess &process, uint64_t isolate)
        : process_(process), isolate_(isolate) {}

    // The green thread whose stack contains `stackPointer`.
    std::optional<RemoteThread> threadOfStack(uint64_t stackPointer) const;
    std::vector<RemoteThread> threads() const; // by id
    std::optional<RemoteThread> thread(uint64_t id) const;
    std::optional<Registers> savedRegisters(const RemoteThread &thread) const;
    void memoryUse(uint64_t &objects, uint64_t &bytes) const;

  private:
    std::optional<RemoteThread> record(uint64_t address) const;

    const TracedProcess &process_;
    uint64_t isolate_;
};

} // namespace saqut::debugger
