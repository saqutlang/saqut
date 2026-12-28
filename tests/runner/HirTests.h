// The parts of `hirTests` that are not the tests/hir programs.
#pragma once

#include "backend/Jit.h"
#include "runner/TestRunner.h"

#include <filesystem>
#include <vector>

namespace saqut::driver {

// The generated type descriptors, the detector of corrupt ones and the ownership table.
void runRuntimeContractTests(const backend::JitOptions &options, const std::filesystem::path &root,
                             TestReport &report);
// tests/rcopt/*.hir: removed pair counts and remaining retain/release counts.
void runRcOptTests(const backend::JitOptions &options,
                   const std::vector<std::filesystem::path> &files, TestReport &report);

} // namespace saqut::driver
