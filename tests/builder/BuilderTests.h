// HeavyIR Builder tests (issue #310): programs built by hand with the Builder must give the same text as tests/hir/*.hir
// and the same output; tests that try to break the API
// (BuilderMisuseTests/BuilderStructureTests).
#pragma once

#include "backend/Jit.h"
#include "heavyir/Builder.h"

#include <functional>
#include <memory>
#include <string>

namespace saqut::driver {

// Test counter: every failed check is printed with its name and details
struct BuilderTestReport {
    int count = 0;
    int failures = 0;
    void check(bool passed, const std::string &name, const std::string &detail = "");
    // action must throw std::logic_error (API misuse)
    void expectLogicError(const std::string &name, const std::function<void()> &action);
    // Run a test group; an unexpected exception does not kill the process, it is recorded as a failed check
    // recorded
    void guard(const std::string &name, const std::function<void()> &body);
};

struct BuilderRunResult {
    int code = -1;
    std::string output;
    std::string errors;
};

// Run the module in a separate process through the JIT (a panic or a leak can kill the process); stdout/stderr
// are captured
BuilderRunResult runBuiltModule(const hir::Module &module, const backend::JitOptions &options);

// counterparts of tests/hir (BuilderTestPrograms.cpp)
std::unique_ptr<hir::Module> buildFibProgram();
std::unique_ptr<hir::Module> buildStructsProgram();
std::unique_ptr<hir::Module> buildStringsProgram();
std::unique_ptr<hir::Module> buildListProgram();
std::unique_ptr<hir::Module> buildUninitBranchProgram();

void runBuilderMisuseTests(BuilderTestReport &report);
void runBuilderStructureTests(BuilderTestReport &report, const backend::JitOptions &options);

// Returns the number of failed tests
int builderTests(const backend::JitOptions &options);

} // namespace saqut::driver
