// The directives that look at what was compiled (optimized LLVM IR, cycle verdicts) instead of at
// what the program did.
#pragma once

#include "backend/Jit.h"
#include "driver/SqtExpectations.h"
#include "driver/TestRunner.h"

#include <functional>
#include <string>

namespace saqut::driver {

// Runs the program once per kind of dump with `run` and checks what it wrote to stderr.
void checkCompiledCode(const SqtExpectations &expected, const std::string &name,
                       const backend::JitOptions &options,
                       const std::function<ProcessResult(const backend::JitOptions &)> &run,
                       TestReport &report);

} // namespace saqut::driver
