#include "backend/Jit.h"
#include "lab/Instrument.h"
#include "backend/ArrayLoopVersioning.h"
#include "backend/CallbackInlining.h"
#include "backend/CpuTarget.h"
#include "backend/PassTimes.h"
#include "backend/PerfMap.h"
#include "support/CompileClock.h"
#include "support/CompilerMutation.h"
#include "backend/Lowering.h"

#include "runtime/Experiment.h"
#include "runtime/cpu_features.h"

#include <cstdio>
#include <cstdlib>
#include <unistd.h>
#include <set>

#include <llvm/ExecutionEngine/Orc/AbsoluteSymbols.h>
#include <llvm/ExecutionEngine/Orc/Debugging/DebuggerSupport.h>
#include <llvm/ExecutionEngine/Orc/JITTargetMachineBuilder.h>
#include <llvm/ExecutionEngine/Orc/LLJIT.h>
#include <llvm/ExecutionEngine/Orc/RTDyldObjectLinkingLayer.h>
#include <llvm/ExecutionEngine/SectionMemoryManager.h>
#include <llvm/Object/ELFObjectFile.h>
#include <llvm/ExecutionEngine/Orc/ThreadSafeModule.h>
#include <llvm/Bitcode/BitcodeReader.h>
#include <llvm/IR/DiagnosticHandler.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/Linker/Linker.h>
#include <llvm/Support/MemoryBuffer.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/PassInstrumentation.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/LegacyPassManager.h>
#include <llvm/IR/Verifier.h>
#include <llvm/Support/FileSystem.h>
#include <llvm/Passes/PassBuilder.h>
#include <llvm/Transforms/InstCombine/InstCombine.h>
#include <llvm/Transforms/Scalar/SimplifyCFG.h>
#include <llvm/Transforms/Instrumentation/AddressSanitizer.h>
#include <llvm/Transforms/Instrumentation/ThreadSanitizer.h>
#include <llvm/Support/CommandLine.h>
#include <llvm/Support/TargetSelect.h>
#include <llvm/Support/raw_ostream.h>
#include <llvm/Target/TargetMachine.h>

namespace saqut::backend {

#ifdef SAQUT_EXPERIMENT
// T-0b experiment (--perf-map): the object layer is an RTDyld layer (what LLJIT picks for ELF
// anyway) whose loaded-object notification appends `address size name` lines of every defined
// function (internal ones too) to /tmp/perf-<pid>.map, the file perf reads for JIT symbols.
static void setupPerfMap(llvm::orc::LLJITBuilder &builder) {
    builder.setObjectLinkingLayerCreator(
        [](llvm::orc::ExecutionSession &session, llvm::jitlink::JITLinkMemoryManager &) -> llvm::Expected<std::unique_ptr<llvm::orc::ObjectLayer>> {
            auto layer = std::make_unique<llvm::orc::RTDyldObjectLinkingLayer>(
                session, [](const llvm::MemoryBuffer &) { return std::make_unique<llvm::SectionMemoryManager>(); });
            layer->setNotifyLoaded([](llvm::orc::MaterializationResponsibility &, const llvm::object::ObjectFile &object,
                                      const llvm::RuntimeDyld::LoadedObjectInfo &info) {
                std::string path = "/tmp/perf-" + std::to_string(getpid()) + ".map";
                std::FILE *file = std::fopen(path.c_str(), "a");
                if (!file) return;
                auto loaded = info.getObjectForDebug(object); // sections carry their load addresses
                for (auto &symbol : object.symbols()) {
                    auto type = symbol.getType();
                    auto name = symbol.getName();
                    auto section = symbol.getSection();
                    if (!type || !name || !section || *type != llvm::object::SymbolRef::ST_Function) continue;
                    if (*section == object.section_end()) continue;
                    uint64_t base = info.getSectionLoadAddress(**section);
                    auto offset = symbol.getValue();
                    if (!offset) continue;
                    uint64_t size = llvm::object::ELFSymbolRef(symbol).getSize();
                    if (!base || !size) continue;
                    // the machine code too (/tmp/perf-<pid>-<name>.bin) so a hot address can be disassembled
                    std::string codePath = "/tmp/perf-" + std::to_string(getpid()) + "-" + name->str() + ".bin";
                    if (std::FILE *code = std::fopen(codePath.c_str(), "wb")) {
                        std::fwrite(reinterpret_cast<const void *>(base + *offset), 1, (size_t)size, code);
                        std::fclose(code);
                    }
                    std::fprintf(file, "%llx %llx %s\n", (unsigned long long)(base + *offset),
                                 (unsigned long long)size, name->str().c_str());
                }
                std::fclose(file);
                (void)loaded;
            });
            return std::unique_ptr<llvm::orc::ObjectLayer>(std::move(layer));
        });
}
#endif

struct Jit::Impl {
    JitOptions opts;
    std::unique_ptr<llvm::orc::LLJIT> jit;
    std::unique_ptr<llvm::TargetMachine> tm; // for the optimization pipeline
    TargetAttrs target;
};

Jit::Jit() : impl_(std::make_unique<Impl>()) {}
Jit::~Jit() = default;

const std::string &Jit::hostCPU() const { return impl_->target.cpu; }
const std::string &Jit::hostTriple() const { return impl_->target.triple; }

static std::string errStr(llvm::Error e) {
    std::string s;
    llvm::raw_string_ostream os(s);
    os << e;
    return s;
}

std::unique_ptr<Jit> Jit::create(const JitOptions &opts, std::string &error) {
    static bool inited = [] {
        llvm::InitializeNativeTarget();
        llvm::InitializeNativeTargetAsmPrinter();
        llvm::InitializeNativeTargetAsmParser(); // for inline asm (syscall)
        // let variable divisions wider than 64 bits (__divti3 etc.) expand to inline code:
        // so that behavior does not depend on libgcc being present in the process.
        const char *args[] = {"saqut", "-expand-div-rem-bits=64"};
        llvm::cl::ParseCommandLineOptions(2, args);
        return true;
    }();
    (void)inited;

    std::unique_ptr<Jit> self(new Jit());
    auto &I = *self->impl_;
    I.opts = opts;
#ifdef SAQUT_TSAN_BUILD
    // TSan build of saqut: the JIT code is instrumented too, also under --debug; without it the
    // counter of a channel released there is not seen and its destruction looks like a race
    I.opts.tsan = true;
    static bool tsanInit = [] {
        // no function entry/exit notes in the generated code: ThreadSanitizer keeps a shadow stack
        // of 64 Ki frames without a bounds check, which saQut recursion overflows (the frames of
        // JIT code are not symbolized anyway)
        const char *args[] = {"saqut", "-tsan-instrument-func-entry-exit=0"};
        llvm::cl::ParseCommandLineOptions(2, args);
        return true;
    }();
    (void)tsanInit;
#endif
#ifdef SAQUT_ASAN_BUILD
    // Not under the debugger: instrumented frames are not the ones the DWARF describes.
    I.opts.asan = !I.opts.debugger; // ASan build of saqut: the JIT code is instrumented too
    static bool asanInit = [] {
        // we do not generate a registration ctor for globals; global instrumentation is off
        const char *args[] = {"saqut", "-asan-globals=0"};
        llvm::cl::ParseCommandLineOptions(2, args);
        return true;
    }();
    (void)asanInit;
#endif

    // All features of the host CPU (AVX2/AVX-512, NEON/SVE...) are on
    auto jtmb = llvm::orc::JITTargetMachineBuilder::detectHost();
    if (!jtmb) { error = errStr(jtmb.takeError()); return nullptr; }
    jtmb->setCodeGenOptLevel(opts.optLevel >= 3 ? llvm::CodeGenOptLevel::Aggressive
                             : opts.optLevel == 0 ? llvm::CodeGenOptLevel::None
                                                  : llvm::CodeGenOptLevel::Default);
    // Debug: large code model -> remote (host) calls become `movabs + call reg`, and no symbol-less PLT stub appears in
    // JIT memory. Stubs make the debugger, when stepping over a call with `next`,
    // unwind the frame wrongly (it mistakes the stub for a frame and runs to a wrong return address).
    if (opts.debugger) jtmb->setCodeModel(llvm::CodeModel::Large);
    I.target.cpu = jtmb->getCPU();
    I.target.features = jtmb->getFeatures().getString();
    I.target.triple = jtmb->getTargetTriple().str();
    I.target.optimized = opts.optLevel > 0;

    auto tm = jtmb->createTargetMachine();
    if (!tm) { error = errStr(tm.takeError()); return nullptr; }
    I.tm = std::move(*tm);
    I.target.dataLayout = I.tm->createDataLayout().getStringRepresentation();

    // Process symbols (libc: malloc, memcpy, ...) are open: dependencies are free,
    // but the runtime will reach them through its own OS abstraction layer.
    llvm::orc::LLJITBuilder builder;
    builder.setJITTargetMachineBuilder(std::move(*jtmb));
#ifdef SAQUT_EXPERIMENT
    if (experiment::state().perfMap) setupPerfMap(builder);
#endif
    auto jit = builder.create();
    if (!jit) { error = errStr(jit.takeError()); return nullptr; }
    I.jit = std::move(*jit);
    if (opts.perfMap)
        writePerfMap(*I.jit, opts.perfNames);

    if (opts.debugger)
        if (auto e = llvm::orc::enableDebuggerSupport(*I.jit)) { error = errStr(std::move(e)); return nullptr; }
    return self;
}

bool Jit::defineHost(const std::string &name, void *addr, std::string &error) {
    auto &J = *impl_->jit;
    llvm::orc::SymbolMap m;
    m[J.mangleAndIntern(name)] = {llvm::orc::ExecutorAddr::fromPtr(addr),
                                  llvm::JITSymbolFlags::Exported | llvm::JITSymbolFlags::Callable};
    if (auto e = J.getMainJITDylib().define(llvm::orc::absoluteSymbols(std::move(m)))) {
        error = errStr(std::move(e));
        return false;
    }
    return true;
}

// LightIR -> a verified, optimized LLVM module (the shared pipeline of JIT and AOT)

// EXPERIMENT (runtime as bitcode, DECISIONS.md K-35 `call_runtime`): SAQUT_RUNTIME_BITCODE=<rt.bc> links
// the clang-compiled runtime into the module before optimization so the optimizer can inline it.
// Runtime functions become available_externally: their bodies only feed inlining, a call that is
// not inlined still goes to the host's runtime. A function that touches a runtime-private global
// (the leak counter, the debug flags) keeps only its declaration, so that state stays single.
static void linkRuntimeBitcode(llvm::Module &mod) {
    const char *path = std::getenv("SAQUT_RUNTIME_BITCODE");
    if (path == nullptr)
        return;
    auto buffer = llvm::MemoryBuffer::getFile(path);
    if (!buffer)
        return;
    auto parsed = llvm::parseBitcodeFile(buffer.get()->getMemBufferRef(), mod.getContext());
    if (!parsed) {
        llvm::consumeError(parsed.takeError());
        return;
    }
    std::unique_ptr<llvm::Module> runtime = std::move(*parsed);
    runtime->setDataLayout(mod.getDataLayout());
    runtime->setTargetTriple(mod.getTargetTriple());
    // eligible = no direct use of a local global, and every local callee is eligible (fixpoint)
    std::set<llvm::Function *> blocked;
    for (bool changed = true; changed;) {
        changed = false;
        for (llvm::Function &function : *runtime) {
            if (function.isDeclaration() || blocked.count(&function))
                continue;
            bool bad = false;
            for (llvm::Instruction &instruction : llvm::instructions(function))
                for (llvm::Value *operand : instruction.operands()) {
                    auto *global = llvm::dyn_cast<llvm::GlobalValue>(operand->stripPointerCasts());
                    if (global == nullptr || !global->hasLocalLinkage())
                        continue;
                    auto *callee = llvm::dyn_cast<llvm::Function>(global);
                    if (callee == nullptr || blocked.count(callee))
                        bad = true;
                }
            if (bad) {
                blocked.insert(&function);
                changed = true;
            }
        }
    }
    for (llvm::Function &function : *runtime) {
        if (function.isDeclaration())
            continue;
        if (blocked.count(&function) && !function.hasLocalLinkage()) {
            function.deleteBody(); // external declaration: the host's definition runs
        } else if (!function.hasLocalLinkage()) {
            function.setLinkage(llvm::GlobalValue::AvailableExternallyLinkage);
        }
    }
    for (llvm::GlobalVariable &variable : runtime->globals())
        if (!variable.hasLocalLinkage() && variable.hasInitializer()) {
            variable.setInitializer(nullptr); // one copy only: the host's (type descriptors)
            variable.setComdat(nullptr);
            variable.setLinkage(llvm::GlobalValue::ExternalLinkage);
        }
    llvm::Linker::linkModules(mod, std::move(runtime), llvm::Linker::LinkOnlyNeeded);
}

static std::unique_ptr<llvm::Module> buildModule(const lir::Module &m, llvm::LLVMContext &ctx, const TargetAttrs &target,
                                                 llvm::TargetMachine *tm, const JitOptions &opts, std::string &error) {
    std::unique_ptr<llvm::Module> mod;
    {
        StageTimer timer(CompileStage::Translate);
        mod = lowerToLLVM(m, ctx, target);
        std::string msg;
        llvm::raw_string_ostream os(msg);
        if (llvm::verifyModule(*mod, &os)) {
            error = "LLVM IR failed verification (lowering error):\n" + msg;
            return nullptr;
        }
    }
    StageTimer timer(CompileStage::Optimize);
    if (opts.asan)
        for (auto &F : *mod)
            if (!F.isDeclaration()) F.addFnAttr(llvm::Attribute::SanitizeAddress);

    if (opts.tsan)
        for (auto &F : *mod)
            if (!F.isDeclaration()) F.addFnAttr(llvm::Attribute::SanitizeThread);

    if (opts.optLevel > 0 && !opts.asan && !opts.tsan)
        linkRuntimeBitcode(*mod);
    if (opts.lab)
        lab::addCounters(*mod, *opts.lab);
    if (opts.optLevel > 0 || opts.asan || opts.tsan) {
        llvm::LoopAnalysisManager lam;
        llvm::FunctionAnalysisManager fam;
        llvm::CGSCCAnalysisManager cgam;
        llvm::ModuleAnalysisManager mam;
        llvm::PipelineTuningOptions pto;
        pto.LoopVectorization = true;
        pto.SLPVectorization = true;
        pto.LoopUnrolling = true;
        pto.LoopInterleaving = true;
        llvm::PassInstrumentationCallbacks instrumentation;
        if (opts.passTimes)
            opts.passTimes->watch(instrumentation);
        llvm::PassBuilder pb(tm, pto, std::nullopt, opts.passTimes ? &instrumentation : nullptr);
        pb.registerModuleAnalyses(mam);
        pb.registerCGSCCAnalyses(cgam);
        pb.registerFunctionAnalyses(fam);
        pb.registerLoopAnalyses(lam);
        pb.crossRegisterProxies(lam, fam, cgam, mam);
        if (opts.asan)
            pb.registerOptimizerLastEPCallback(
                [](llvm::ModulePassManager &mpm, llvm::OptimizationLevel, llvm::ThinOrFullLTOPhase) {
                    llvm::AddressSanitizerOptions ao;
                    ao.InsertVersionCheck = false; // the runtime may use GCC's libasan
                    ao.UseAfterReturn = llvm::AsanDetectStackUseAfterReturnMode::Never;
                    mpm.addPass(llvm::AddressSanitizerPass(ao, false, false, llvm::AsanDtorKind::None,
                                                           llvm::AsanCtorKind::None));
                });
        // The accesses of the generated code are reported to the libtsan of this binary. No module
        // constructor: the process has initialized it already.
        if (opts.tsan)
            pb.registerOptimizerLastEPCallback(
                [](llvm::ModulePassManager &mpm, llvm::OptimizationLevel, llvm::ThinOrFullLTOPhase) {
                    mpm.addPass(llvm::createModuleToFunctionPassAdaptor(llvm::ThreadSanitizerPass()));
                });
        // a debug build keeps the calls of the program: nothing to gain there
        if (opts.optLevel > 1 && !opts.debugger) {
            pb.registerPipelineEarlySimplificationEPCallback(
                [](llvm::ModulePassManager &mpm, llvm::OptimizationLevel, llvm::ThinOrFullLTOPhase) {
                    mpm.addPass(CallbackInliningPass());
                });
            pb.registerOptimizerEarlyEPCallback(
                [&pb](llvm::ModulePassManager &mpm, llvm::OptimizationLevel level,
                      llvm::ThinOrFullLTOPhase phase) {
                    mpm.addPass(CallbackCallerSimplificationPass(
                        pb.buildFunctionSimplificationPipeline(level, phase)));
                });
            // in front of the vectorizer: a loop without checks and header reads can be vectorized
            pb.registerVectorizerStartEPCallback(
                [](llvm::FunctionPassManager &fpm, llvm::OptimizationLevel) {
                    fpm.addPass(ArrayLoopVersioningPass());
                    fpm.addPass(llvm::SimplifyCFGPass());
                    fpm.addPass(llvm::InstCombinePass());
                });
        }
        if (opts.optLevel == 0) {
            pb.buildO0DefaultPipeline(llvm::OptimizationLevel::O0).run(*mod, mam);
        } else {
            auto level = opts.optLevel >= 3 ? llvm::OptimizationLevel::O3
                       : opts.optLevel == 2 ? llvm::OptimizationLevel::O2
                                            : llvm::OptimizationLevel::O1;
            pb.buildPerModuleDefaultPipeline(level).run(*mod, mam);
        }
    }
    if (opts.lab)
        lab::addTimers(*mod, *opts.lab);
    if (opts.dumpLLVM) {
        llvm::errs() << "---- optimize LLVM IR: " << m.name << " ----\n";
        mod->print(llvm::errs(), nullptr);
    }
    return mod;
}

bool Jit::add(const lir::Module &m, std::string &error) {
    auto &I = *impl_;
    auto ctx = std::make_unique<llvm::LLVMContext>();
    std::vector<Remark> remarks;
    if (I.opts.onRemarks)
        ctx->setDiagnosticHandler(remarkCollector(remarks));
    auto mod = buildModule(m, *ctx, I.target, I.tm.get(), I.opts, error);
    if (!mod) return false;
    if (I.opts.onRemarks) { // code generation, which comes later, says nothing that is listened to
        ctx->setDiagnosticHandler(std::make_unique<llvm::DiagnosticHandler>());
        I.opts.onRemarks(remarks);
    }
    if (auto e = I.jit->addIRModule(
            llvm::orc::ThreadSafeModule(std::move(mod), llvm::orc::ThreadSafeContext(std::move(ctx))))) {
        error = errStr(std::move(e));
        return false;
    }
    return true;
}

namespace {

// What an ahead-of-time compilation works on: the optimized module and the host's target machine.
struct HostCode {
    llvm::LLVMContext context;
    std::unique_ptr<llvm::TargetMachine> machine;
    std::unique_ptr<llvm::Module> module;
};

// `--cpu`: the level and the listed features instead of everything this computer has.
void restrictTo(const CpuTarget &cpu, llvm::orc::JITTargetMachineBuilder &builder) {
    builder.setCPU(cpu.level);
    builder.getFeatures() = llvm::SubtargetFeatures();
#define SAQUT_CPU_FEATURE(identifier, llvmName, word, bit, state)                                  \
    if (cpu.extra & rt::cpuFeatureBit(rt::CpuFeature::identifier))                                 \
        builder.getFeatures().AddFeature(llvmName);
#include "runtime/CpuFeatures.def"
#undef SAQUT_CPU_FEATURE
}

// The target machine and the attributes the functions get for it.
bool selectHost(const JitOptions &opts, HostCode &code, TargetAttrs &target, std::string &error) {
    StageTimer timer(CompileStage::Translate);
    static bool inited = [] {
        llvm::InitializeNativeTarget();
        llvm::InitializeNativeTargetAsmPrinter();
        llvm::InitializeNativeTargetAsmParser();
        const char *args[] = {"saqut", "-expand-div-rem-bits=64"};
        llvm::cl::ParseCommandLineOptions(2, args);
        return true;
    }();
    (void)inited;
    auto jtmb = llvm::orc::JITTargetMachineBuilder::detectHost();
    if (!jtmb) { error = errStr(jtmb.takeError()); return false; }
    if (opts.cpu) {
        restrictTo(*opts.cpu, *jtmb);
        target.tune = opts.cpu->tune;
    }
    jtmb->setRelocationModel(llvm::Reloc::PIC_); // for PIE executables
    // The model the JIT links with. Left unset, the builder assumes a JIT and picks the large one:
    // bigger frames, so a recursion overflows much earlier in the executable than under `run`.
    if (compilerMutation() != 465) // mutation 465: the large code model
        jtmb->setCodeModel(llvm::CodeModel::Small);
    jtmb->setCodeGenOptLevel(opts.optLevel >= 3 ? llvm::CodeGenOptLevel::Aggressive
                             : opts.optLevel == 0 ? llvm::CodeGenOptLevel::None
                                                  : llvm::CodeGenOptLevel::Default);
    target.cpu = jtmb->getCPU();
    target.features = jtmb->getFeatures().getString();
    target.triple = jtmb->getTargetTriple().str();
    target.optimized = opts.optLevel > 0;
    auto tm = jtmb->createTargetMachine();
    if (!tm) { error = errStr(tm.takeError()); return false; }
    target.dataLayout = (*tm)->createDataLayout().getStringRepresentation();
    code.machine = std::move(*tm);
    return true;
}

bool buildHostCode(const lir::Module &m, const JitOptions &opts, HostCode &code, std::string &error,
                   std::unique_ptr<llvm::DiagnosticHandler> handler = nullptr) {
    if (handler)
        code.context.setDiagnosticHandler(std::move(handler));
    TargetAttrs target;
    if (!selectHost(opts, code, target, error))
        return false;
    JitOptions o = opts;
    o.asan = false;
    o.tsan = false;
    code.module = buildModule(m, code.context, target, code.machine.get(), o, error);
    if (!code.module) return false;
    return true;
}

bool writeMachineCode(HostCode &code, llvm::raw_pwrite_stream &out, llvm::CodeGenFileType type,
                      std::string &error) {
    StageTimer timer(CompileStage::MachineCode);
    llvm::legacy::PassManager pm;
    if (code.machine->addPassesToEmitFile(pm, out, nullptr, type)) {
        error = "the target cannot produce this kind of file";
        return false;
    }
    pm.run(*code.module);
    return true;
}

// The lines of one function in the assembly of a module: from its label to its `.size`.
std::string assemblyOf(llvm::StringRef text, const std::string &name) {
    std::string label = name + ":", size = "\t.size\t" + name + ",", found;
    bool inside = false;
    while (!text.empty()) {
        auto [line, rest] = text.split('\n');
        text = rest;
        inside = inside || line.starts_with(label);
        if (inside)
            found += line.str() + "\n";
        if (inside && line.starts_with(size))
            break;
    }
    return found;
}

} // namespace

bool emitObject(const lir::Module &m, const JitOptions &opts, const std::string &path,
                std::string &error) {
    HostCode code;
    if (!buildHostCode(m, opts, code, error))
        return false;
    std::error_code ec;
    llvm::raw_fd_ostream out(path, ec, llvm::sys::fs::OF_None);
    if (ec) { error = path + ": " + ec.message(); return false; }
    if (!writeMachineCode(code, out, llvm::CodeGenFileType::ObjectFile, error))
        return false;
    out.flush();
    return true;
}

bool emitListing(const lir::Module &m, const JitOptions &opts, bool assembly,
                 const std::vector<std::string> &names, std::string &out, std::string &error) {
    HostCode code;
    if (!buildHostCode(m, opts, code, error))
        return false;
    llvm::SmallString<0> text;
    llvm::raw_svector_ostream stream(text);
    if (assembly) {
        if (!writeMachineCode(code, stream, llvm::CodeGenFileType::AssemblyFile, error))
            return false;
        for (const std::string &name : names)
            out += assemblyOf(text.str(), name) + "\n";
        return true;
    }
    for (const std::string &name : names)
        if (const llvm::Function *function = code.module->getFunction(name)) {
            function->print(stream);
            stream << "\n";
        }
    out += text.str().str();
    return true;
}

bool collectRemarks(const lir::Module &m, const JitOptions &opts, std::vector<Remark> &remarks,
                    std::string &error) {
    HostCode code;
    return buildHostCode(m, opts, code, error, remarkCollector(remarks));
}

void *Jit::lookup(const std::string &name, std::string &error) {
    auto sym = impl_->jit->lookup(name);
    if (!sym) { error = errStr(sym.takeError()); return nullptr; }
    return sym->toPtr<void *>();
}

} // namespace saqut::backend
