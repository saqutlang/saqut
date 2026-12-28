// Compile, run and check (driver/Execute.h).
#include "driver/Execute.h"

#include "driver/HirSource.h"
#include "heavyir/CycleAnalysis.h"
#include "runtime/Foreign.h"
#include "runtime/isolate.h"
#include "runtime/rt.h"

#include <cstdio>

namespace saqut::driver {

namespace {

struct MainCall {
    void *function;
    bool returnsVoid;
    bool debugReport;
    void (*beforeMain)() = nullptr;
    int64_t returned = 0;
};

// Runs on the isolate's own aligned stack (B1): main, then the program-end collection.
void mainThunk(void *argument) {
    auto *call = static_cast<MainCall *>(argument);
    if (call->beforeMain)
        call->beforeMain();
    if (call->returnsVoid)
        reinterpret_cast<void (*)()>(call->function)();
    else
        call->returned = reinterpret_cast<int64_t (*)()>(call->function)();
    rt::finishProgram(call->debugReport);
}

// A JIT with the runtime symbols and the module; null with the reason in `error`.
void *buildEntry(CompiledProgram &program, const backend::JitOptions &options, std::string &error) {
    program.jit = backend::Jit::create(options, error);
    bool ok = static_cast<bool>(program.jit);
    for (const auto *table : {&rt::symbols(), &rt::foreignSymbols()})
        for (auto &[name, address] : *table)
            if (ok)
                ok = program.jit->defineHost(name, address, error);
    if (ok)
        ok = program.jit->add(*program.lowered, error);
    return ok ? program.jit->lookup("main", error) : nullptr;
}

// Silent when the counts agree: the line is the compiler's own check, not the program's output.
int checkDescriptors(bool report) {
    auto stats = rt::debugStats();
    bool failed = stats.created != stats.validated && !rt::anyThreadPanicked();
    if (report || failed)
        std::fprintf(stderr, "saqut-desc: created=%lld validated=%lld\n",
                     static_cast<long long>(stats.created),
                     static_cast<long long>(stats.validated));
    if (!failed)
        return 0;
    std::fprintf(stderr,
                 "DESC: %lld objects were created but only %lld had their header validated at "
                 "death\n",
                 static_cast<long long>(stats.created), static_cast<long long>(stats.validated));
    return 4;
}

} // namespace

bool compileForRun(const hir::Module &module, const backend::JitOptions &options, bool dumpLIR,
                   CompiledProgram &program) {
    std::string error;
    program.lowered = lowerChecked(module, error, options.debugger, false,
                                   static_cast<bool>(options.onRemarks));
    if (!program.lowered) {
        std::fprintf(stderr, "saqut: %s\n", error.c_str());
        return false;
    }
    if (dumpLIR)
        std::fputs(lir::print(*program.lowered).c_str(), stdout);
    if (options.dumpCycles)
        std::fputs(hir::CycleAnalysis(module).dump().c_str(), stderr);
    if (!checkEntryPoint(module))
        return false;
    program.returnsVoid = module.getFunction("main")->retType->isVoid();
    program.entry = buildEntry(program, options, error);
    if (!program.entry) {
        std::fprintf(stderr, "saqut: %s\n", error.c_str());
        return false;
    }
    return true;
}

RunOutcome runCompiled(const CompiledProgram &program, const ExecuteOptions &execute) {
    MainCall call{program.entry, program.returnsVoid, execute.runtimeChecks, execute.beforeMain};
    rt::Isolate *isolate = rt::isolateCreate();
    rt::runOnNewStack(isolate, static_cast<size_t>(execute.stackKB) * 1024, mainThunk, &call);
    RunOutcome outcome;
    outcome.returned = call.returned;
    outcome.finished = std::chrono::steady_clock::now();
    std::fflush(stdout);
    outcome.liveAllocations = rt::liveAllocations();
    rt::isolateDestroy(isolate);
    return outcome;
}

int checkOutcome(const RunOutcome &outcome, bool runtimeChecks, bool reportDescriptors) {
    if (outcome.liveAllocations != 0 && (rt::strictLeaks() || !rt::anyThreadPanicked())) {
        std::fprintf(stderr, "LEAK: %lld live allocations when @main finished\n",
                     static_cast<long long>(outcome.liveAllocations));
        return 3;
    }
    if (runtimeChecks)
        if (int code = checkDescriptors(reportDescriptors))
            return code;
    return static_cast<int>(outcome.returned);
}

int executeModule(const hir::Module &module, const backend::JitOptions &options,
                  const ExecuteOptions &execute) {
    rt::setDebugChecks(execute.runtimeChecks);
    auto begin = std::chrono::steady_clock::now();
    CompiledProgram program;
    if (!compileForRun(module, options, execute.dumpLIR, program))
        return 1;
    auto compiled = std::chrono::steady_clock::now();
    RunOutcome outcome = runCompiled(program, execute);
    if (execute.timing) {
        auto milliseconds = [](auto from, auto to) {
            return std::chrono::duration<double, std::milli>(to - from).count();
        };
        std::fprintf(stderr, "[saqut] lower+compile: %.1f ms, run: %.1f ms\n",
                     milliseconds(begin, compiled), milliseconds(compiled, outcome.finished));
    }
    return checkOutcome(outcome, execute.runtimeChecks, execute.reportDescriptors);
}

} // namespace saqut::driver
