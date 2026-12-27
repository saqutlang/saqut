// AOT: HeavyIR module -> object file -> executable linked with the runtime (driver/Linker.h).
#include "driver/HirDriver.h"

#include "backend/CpuTarget.h"

#include "driver/HirSource.h"
#include "driver/Linker.h"
#include "driver/OutputFile.h"
#include "heavyir/RuntimeDeclarations.h"
#include "lab/Plan.h"
#include "lightir/Builder.h"
#include "support/CompileClock.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>

namespace saqut::driver {

namespace {

// C entry point: int main() { rt_aot_init(); r = saqut_main(); return rt_aot_finish(r); }
void addEntryBridge(lir::Module &module, const backend::JitOptions &options) {
    auto &types = module.types;
    auto *userMain = module.getFunction("main");
    userMain->name = "saqut_main"; // linkage name; the visible name stays "main"
    bool profile = !options.profileOutput.empty();
    if (profile) // inlined into the bridge, which has no line information, it would lose its own
        userMain->attrs |= lir::FnAttr::NoInline;
    if ((options.debugger || profile) && userMain->dbgName.empty())
        userMain->dbgName = "main";
    auto *init = hir::declareRuntimeFunction(module, hir::RuntimeId::rt_aot_init);
    auto *finish = hir::declareRuntimeFunction(module, hir::RuntimeId::rt_aot_finish);
    auto *run = hir::declareRuntimeFunction(module, hir::RuntimeId::rt_aot_run);
    lir::Builder builder(module);
    // saqut_entry(): the program on the runtime's own stack (rt_aot_run switches to it)
    auto *entry = module.addFunction("saqut_entry", types.i64(), {});
    builder.setInsertPoint(entry->addBlock("entry"));
    lir::Value *result = builder.i64(0);
    if (userMain->retType->isVoid())
        builder.call(userMain, {});
    else
        result = builder.call(userMain, {});
    builder.ret(result);
    auto *main = module.addFunction("main", types.i32(), {types.i32(), types.ptr()});
    builder.setInsertPoint(main->addBlock("entry"));
    // Before anything else: nothing of the target's instructions has run yet.
    // mutation 1028: no start-up check
    if (const backend::CpuTarget *cpu = options.cpu; cpu && cpu->needs && compilerMutation() != 1028) {
        std::string needs = cpu->needs;
        if (cpu->isNative)
            needs += std::string(" (") + cpu->tune + ")";
        builder.call(hir::declareRuntimeFunction(module, hir::RuntimeId::rt_cpu_require),
                     {builder.i64(static_cast<int64_t>(cpu->required)),
                      module.addString("saqut.cpu.needs", needs, true)});
    }
    if (profile) // the sampler starts before the runtime has any thread
        builder.call(hir::declareRuntimeFunction(module, hir::RuntimeId::rt_profile_start),
                     {module.addString("saqut.profile.output", options.profileOutput, true)});
    if (options.lab) { // the lab starts before the runtime has any thread
        const lab::Plan &plan = *options.lab;
        builder.call(hir::declareRuntimeFunction(module, hir::RuntimeId::rt_lab_start),
                     {module.addString("saqut.lab.output", plan.output, true),
                      module.addString("saqut.lab.table", lab::tableText(plan), true),
                      module.addString("saqut.lab.program", plan.programFolder, true),
                      module.addString("saqut.lab.compiler", plan.compilerFolder, true),
                      module.addString("saqut.lab.findings", plan.findings, true)});
    }
    builder.call(init, {main->arg(0), main->arg(1)});
    builder.ret(builder.call(finish, {builder.call(run, {})}));
}

// Object and executable are made in a private directory; only a finished executable is renamed to
// `out`, so a failure leaves whatever was there.
int writeExecutable(const lir::Module &module, const backend::JitOptions &options,
                    const std::string &out) {
    RuntimeKind runtime = options.lab                     ? RuntimeKind::Lab
                          : !options.profileOutput.empty() ? RuntimeKind::Profile
                                                           : RuntimeKind::Plain;
    if (!checkLinkerFiles(runtime))
        return 1;
    BuildDirectory directory;
    if (!directory.create(out))
        return 2;
    std::string object = directory.file("program.o"), error;
    // mutation 461: the output is written in place
    std::string linked = compilerMutation() == 461 ? out : directory.file("program");
    if (!backend::emitObject(module, options, object, error)) {
        std::fprintf(stderr, "saqut: %s\n", error.c_str());
        return 1;
    }
    std::error_code failed;
    if (std::getenv("SAQUT_KEEP_OBJ"))
        std::filesystem::copy_file(object, out + ".o",
                                   std::filesystem::copy_options::overwrite_existing, failed);
    {
        StageTimer timer(CompileStage::Link);
        if (!linkExecutable(object, linked, runtime))
            return 1;
    }
    if (std::rename(linked.c_str(), out.c_str()) != 0) {
        std::fprintf(stderr, "saqut: cannot write '%s': %s\n", out.c_str(), std::strerror(errno));
        return 2;
    }
    return 0;
}

} // namespace

namespace {

// The LightIR of the executable; null: the error was reported.
std::unique_ptr<lir::Module> lowerProgram(const hir::Module &module,
                                          const backend::JitOptions &options) {
    StageTimer timer(CompileStage::Lower);
    std::string error;
    // `lab` wants the lines of the calls, without changing the code
    auto lowered = lowerChecked(module, error, options.debugger, !options.profileOutput.empty(),
                                options.lab != nullptr, options.lab != nullptr);
    if (!lowered) {
        std::fprintf(stderr, "saqut: %s\n", error.c_str());
        return nullptr;
    }
    if (CompileClock *clock = CompileClock::active()) {
        size_t bodies = std::count_if(lowered->functions().begin(), lowered->functions().end(),
                                      [](const auto &f) { return !f->isDeclaration(); });
        clock->generatedFunctions = bodies - clock->userFunctions - clock->standardFunctions;
    }
    addEntryBridge(*lowered, options);
    if (auto errors = lir::verify(*lowered); !errors.empty()) {
        std::fprintf(stderr, "saqut: entry bridge: %s\n", errors[0].c_str());
        return nullptr;
    }
    return lowered;
}

} // namespace

int buildModule(const hir::Module &module, const backend::JitOptions &options,
                const std::string &out) {
    if (!checkEntryPoint(module))
        return 1;
    std::unique_ptr<lir::Module> lowered = lowerProgram(module, options);
    if (!lowered)
        return 1;
    return writeExecutable(*lowered, options, out);
}

} // namespace saqut::driver
