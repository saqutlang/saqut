// The parts of `hirTests` that are not the tests/hir programs.
#pragma once

#include "backend/Jit.h"
#include "driver/TestRunner.h"

#include <filesystem>

namespace saqut::driver {

// The generated type descriptors, the detector of corrupt ones and the ownership table.
void runRuntimeContractTests(const backend::JitOptions &options, const std::filesystem::path &root,
                             TestReport &report);
// tests/rcopt/*.hir: removed pair counts and remaining retain/release counts.
void runRcOptTests(const backend::JitOptions &options, const std::filesystem::path &root,
                   TestReport &report);

} // namespace saqut::driver
