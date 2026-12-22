// .hir files: run, AOT build, format, lower. Execution is in Execute.cpp, AOT in AotBuild.cpp,
// the tests in HirTests.cpp.
#include "driver/HirDriver.h"

#include "driver/Execute.h"
#include "driver/HirSource.h"
#include "runtime/rt.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>

namespace saqut::driver {

namespace {

// A .hir file as a verified module; null after printing every error.
std::unique_ptr<hir::Module> loadReporting(const char *path) {
    std::string error;
    std::vector<std::string> errors;
    auto module = loadHir(path, error, &errors);
    if (!module) {
        if (errors.empty())
            std::fprintf(stderr, "%s\n", error.c_str());
        for (auto &one : errors)
            std::fprintf(stderr, "%s\n", one.c_str());
    }
    return module;
}

int execute(const hir::Module &module, const backend::JitOptions &options, bool dumpLIR,
            bool timing) {
    ExecuteOptions how;
    how.dumpLIR = dumpLIR;
    how.timing = timing;
    how.runtimeChecks = options.debugger;
    return executeModule(module, options, how);
}

} // namespace

int hirRun(const char *path, const backend::JitOptions &opts, bool dumpLIR, bool timing) {
    auto module = loadReporting(path);
    if (!module)
        return 1;
    applyRcOpt(*module, opts);
    return execute(*module, opts, dumpLIR, timing);
}

// JIT-run a ready (verified) HeavyIR module (for frontends). args: program arguments.
hir::RcOptStats applyRcOpt(hir::Module &m, const backend::JitOptions &opts) {
    if (opts.optLevel < 1 || !opts.rcOpt)
        return {};
    auto st = hir::rcOpt(m);
    if (auto errs = hir::verify(m); !errs.empty()) {
        // a broken module must not be compiled, let alone run
        std::fflush(stdout);
        std::fprintf(stderr,
                     "saqut: internal error: HeavyIR failed verification after rc-opt: %s\n",
                     errs[0].c_str());
        std::exit(1);
    }
    return st;
}

int runModuleForDebugger(const hir::Module &m, const backend::JitOptions &opts,
                         const std::vector<std::string> &args, void (*beforeMain)()) {
    rt::setProgramArgs(args);
    ExecuteOptions how;
    how.beforeMain = beforeMain;
    return executeModule(m, opts, how);
}

int runModule(const hir::Module &m, const backend::JitOptions &opts, bool dumpLIR, bool timing,
              const std::vector<std::string> &args) {
    rt::setProgramArgs(args);
    return execute(m, opts, dumpLIR, timing);
}

int hirBuild(const char *path, const backend::JitOptions &opts, const char *outPath) {
    auto module = loadReporting(path);
    if (!module)
        return 1;
    applyRcOpt(*module, opts);
    return buildModule(*module, opts,
                       outPath ? outPath : std::filesystem::path(path).stem().string());
}

int hirFmt(const char *path) {
    std::string error;
    auto module = loadHir(path, error);
    if (!module) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    std::fputs(hir::print(*module).c_str(), stdout);
    return 0;
}

int hirLower(const char *path) {
    std::string error;
    auto module = loadHir(path, error);
    auto lowered = module ? lowerChecked(*module, error) : nullptr;
    if (!lowered) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    std::fputs(lir::print(*lowered).c_str(), stdout);
    return 0;
}

} // namespace saqut::driver
