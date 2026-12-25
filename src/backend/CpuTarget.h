// The processors `saqut build --cpu` and `saqut ir --cpu` know (DECISIONS.md K-167): one table for
// the names, the LLVM settings of the generated code and what an executable requires at start-up.
#pragma once

#include <cstdint>
#include <string>

namespace saqut::backend {

struct CpuTarget {
    const char *name;    // as written after --cpu
    const char *level;   // the LLVM processor whose instructions are allowed
    uint64_t extra;      // features (runtime/cpu_features.h) allowed beyond the level
    const char *tune;    // the LLVM processor the code is scheduled for
    const char *needs;   // "... needs <this>": null if every x86-64 will do
    uint64_t required;   // what the start-up check asks for
    bool isNative = false; // level/extra/required are those of this computer
};

// Null: no such name.
const CpuTarget *findCpuTarget(const std::string &name);
// "v1, v2, v3, v4, native, skylake, znver3"
std::string cpuTargetNames();
// The target of `build` without --cpu.
const CpuTarget &defaultCpuTarget();

} // namespace saqut::backend
