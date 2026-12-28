// JIT execution of a verified HeavyIR module in three stages: compile, run, check the outcome.
#pragma once

#include "backend/Jit.h"
#include "heavyir/HIR.h"
#include "lightir/IR.h"

#include <chrono>
#include <cstdint>
#include <memory>

namespace saqut::driver {

struct ExecuteOptions {
    bool dumpLIR = false;
    bool timing = false;
    unsigned stackKB = 0;           // 0: the runtime's default stack of @main
    bool runtimeChecks = false;     // every heap object's desc is validated at birth and death
    bool reportDescriptors = false; // the test runner asks for the counts of every run
    void (*beforeMain)() = nullptr; // called on the program's first thread before `main`
};

// Machine code ready to be called. The members die in reverse order: the JIT before the LightIR.
struct CompiledProgram {
    std::unique_ptr<lir::Module> lowered;
    std::unique_ptr<backend::Jit> jit;
    void *entry = nullptr; // @main
    bool returnsVoid = false;
};

struct RunOutcome {
    int64_t returned = 0;
    int64_t liveAllocations = 0; // after @main and the program-end collection
    std::chrono::steady_clock::time_point finished;
};

// HeavyIR -> LightIR -> machine code. False after reporting why.
bool compileForRun(const hir::Module &module, const backend::JitOptions &options, bool dumpLIR,
                   CompiledProgram &program);

// Calls @main on a new isolate's own stack.
RunOutcome runCompiled(const CompiledProgram &program, const ExecuteOptions &execute);

// The exit code of a finished run: 3 for a leak, 4 for unvalidated objects, else what @main gave.
int checkOutcome(const RunOutcome &outcome, bool runtimeChecks, bool reportDescriptors = false);

// The three stages in a row.
int executeModule(const hir::Module &module, const backend::JitOptions &options,
                  const ExecuteOptions &execute);

} // namespace saqut::driver
