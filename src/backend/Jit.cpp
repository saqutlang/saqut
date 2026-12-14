#include "backend/Jit.h"
#include "backend/Lowering.h"

#include <llvm/ExecutionEngine/Orc/AbsoluteSymbols.h>
#include <llvm/ExecutionEngine/Orc/Debugging/DebuggerSupport.h>
#include <llvm/ExecutionEngine/Orc/JITTargetMachineBuilder.h>
#include <llvm/ExecutionEngine/Orc/LLJIT.h>
#include <llvm/ExecutionEngine/Orc/ThreadSafeModule.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/LegacyPassManager.h>
#include <llvm/IR/Verifier.h>
#include <llvm/Support/FileSystem.h>
#include <llvm/Passes/PassBuilder.h>
#include <llvm/Transforms/Instrumentation/AddressSanitizer.h>
#include <llvm/Support/CommandLine.h>
#include <llvm/Support/TargetSelect.h>
#include <llvm/Support/raw_ostream.h>
#include <llvm/Target/TargetMachine.h>

namespace saqut::backend {

struct Jit::Impl {
    JitOptions opts;
    std::unique_ptr<llvm::orc::LLJIT> jit;
    std::unique_ptr<llvm::TargetMachine> tm; // optimizasyon pipeline'ı için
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
        llvm::InitializeNativeTargetAsmParser(); // inline asm (syscall) için
        // 64 bitten geniş değişken bölmeler (__divti3 vb.) inline koda açılsın:
        // davranış libgcc'nin process'te bulunup bulunmamasına bağlı kalmasın.
        const char *args[] = {"saqut", "-expand-div-rem-bits=64"};
        llvm::cl::ParseCommandLineOptions(2, args);
        return true;
    }();
    (void)inited;

    std::unique_ptr<Jit> self(new Jit());
    auto &I = *self->impl_;
    I.opts = opts;
#ifdef SAQUT_ASAN_BUILD
    I.opts.asan = true; // ASan'lı saqut: JIT kodu da her zaman enstrümante
    static bool asanInit = [] {
        // globaller için kayıt ctor'u üretmiyoruz; global enstrümantasyonu kapalı
        const char *args[] = {"saqut", "-asan-globals=0"};
        llvm::cl::ParseCommandLineOptions(2, args);
        return true;
    }();
    (void)asanInit;
#endif

    // Host CPU'nun tüm özellikleri (AVX2/AVX-512, NEON/SVE...) açık
    auto jtmb = llvm::orc::JITTargetMachineBuilder::detectHost();
    if (!jtmb) { error = errStr(jtmb.takeError()); return nullptr; }
    jtmb->setCodeGenOptLevel(opts.optLevel >= 3 ? llvm::CodeGenOptLevel::Aggressive
                             : opts.optLevel == 0 ? llvm::CodeGenOptLevel::None
                                                  : llvm::CodeGenOptLevel::Default);
    // Debug: büyük kod modeli -> uzak (host) çağrılar `movabs + call reg` olur, JIT belleğinde
    // sembolsüz PLT stub'ı oluşmaz. Stub'lar debugger'ın `next` ile çağrı üzerinden adım atarken
    // çerçeveyi yanlış çözmesine yol açıyor (stub'ı çerçeve sanıp yanlış dönüş adresine koşuyor).
    if (opts.debugger) jtmb->setCodeModel(llvm::CodeModel::Large);
    I.target.cpu = jtmb->getCPU();
    I.target.features = jtmb->getFeatures().getString();
    I.target.triple = jtmb->getTargetTriple().str();
    I.target.optimized = opts.optLevel > 0;

    auto tm = jtmb->createTargetMachine();
    if (!tm) { error = errStr(tm.takeError()); return nullptr; }
    I.tm = std::move(*tm);
    I.target.dataLayout = I.tm->createDataLayout().getStringRepresentation();

    // Process sembolleri (libc: malloc, memcpy, ...) açık: bağımlılık serbest,
    // ama runtime bunlara kendi OS soyutlama katmanı üzerinden gidecek.
    auto jit = llvm::orc::LLJITBuilder().setJITTargetMachineBuilder(std::move(*jtmb)).create();
    if (!jit) { error = errStr(jit.takeError()); return nullptr; }
    I.jit = std::move(*jit);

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

// LightIR -> doğrulanmış, optimize edilmiş LLVM modülü (JIT ve AOT ortak hattı)
static std::unique_ptr<llvm::Module> buildModule(const lir::Module &m, llvm::LLVMContext &ctx, const TargetAttrs &target,
                                                 llvm::TargetMachine *tm, const JitOptions &opts, std::string &error) {
    auto mod = lowerToLLVM(m, ctx, target);
    {
        std::string msg;
        llvm::raw_string_ostream os(msg);
        if (llvm::verifyModule(*mod, &os)) {
            error = "LLVM IR doğrulanamadı (lowering hatası):\n" + msg;
            return nullptr;
        }
    }
    if (opts.asan)
        for (auto &F : *mod)
            if (!F.isDeclaration()) F.addFnAttr(llvm::Attribute::SanitizeAddress);

    if (opts.optLevel > 0 || opts.asan) {
        llvm::LoopAnalysisManager lam;
        llvm::FunctionAnalysisManager fam;
        llvm::CGSCCAnalysisManager cgam;
        llvm::ModuleAnalysisManager mam;
        llvm::PipelineTuningOptions pto;
        pto.LoopVectorization = true;
        pto.SLPVectorization = true;
        pto.LoopUnrolling = true;
        pto.LoopInterleaving = true;
        llvm::PassBuilder pb(tm, pto);
        pb.registerModuleAnalyses(mam);
        pb.registerCGSCCAnalyses(cgam);
        pb.registerFunctionAnalyses(fam);
        pb.registerLoopAnalyses(lam);
        pb.crossRegisterProxies(lam, fam, cgam, mam);
        if (opts.asan)
            pb.registerOptimizerLastEPCallback(
                [](llvm::ModulePassManager &mpm, llvm::OptimizationLevel, llvm::ThinOrFullLTOPhase) {
                    llvm::AddressSanitizerOptions ao;
                    ao.InsertVersionCheck = false; // runtime GCC libasan olabilir
                    ao.UseAfterReturn = llvm::AsanDetectStackUseAfterReturnMode::Never;
                    mpm.addPass(llvm::AddressSanitizerPass(ao, false, false, llvm::AsanDtorKind::None,
                                                           llvm::AsanCtorKind::None));
                });
        if (opts.optLevel == 0) {
            pb.buildO0DefaultPipeline(llvm::OptimizationLevel::O0).run(*mod, mam);
        } else {
            auto level = opts.optLevel >= 3 ? llvm::OptimizationLevel::O3
                       : opts.optLevel == 2 ? llvm::OptimizationLevel::O2
                                            : llvm::OptimizationLevel::O1;
            pb.buildPerModuleDefaultPipeline(level).run(*mod, mam);
        }
    }
    if (opts.dumpLLVM) {
        llvm::errs() << "---- optimize LLVM IR: " << m.name << " ----\n";
        mod->print(llvm::errs(), nullptr);
    }
    return mod;
}

bool Jit::add(const lir::Module &m, std::string &error) {
    auto &I = *impl_;
    auto ctx = std::make_unique<llvm::LLVMContext>();
    auto mod = buildModule(m, *ctx, I.target, I.tm.get(), I.opts, error);
    if (!mod) return false;
    if (auto e = I.jit->addIRModule(
            llvm::orc::ThreadSafeModule(std::move(mod), llvm::orc::ThreadSafeContext(std::move(ctx))))) {
        error = errStr(std::move(e));
        return false;
    }
    return true;
}

bool emitObject(const lir::Module &m, const JitOptions &opts, const std::string &path, std::string &error) {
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
    jtmb->setRelocationModel(llvm::Reloc::PIC_); // PIE yürütülebilir dosyalar için
    jtmb->setCodeGenOptLevel(opts.optLevel >= 3 ? llvm::CodeGenOptLevel::Aggressive
                             : opts.optLevel == 0 ? llvm::CodeGenOptLevel::None
                                                  : llvm::CodeGenOptLevel::Default);
    TargetAttrs target;
    target.cpu = jtmb->getCPU();
    target.features = jtmb->getFeatures().getString();
    target.triple = jtmb->getTargetTriple().str();
    target.optimized = opts.optLevel > 0;
    auto tm = jtmb->createTargetMachine();
    if (!tm) { error = errStr(tm.takeError()); return false; }
    target.dataLayout = (*tm)->createDataLayout().getStringRepresentation();

    llvm::LLVMContext ctx;
    JitOptions o = opts;
    o.asan = false;
    auto mod = buildModule(m, ctx, target, tm->get(), o, error);
    if (!mod) return false;
    std::error_code ec;
    llvm::raw_fd_ostream out(path, ec, llvm::sys::fs::OF_None);
    if (ec) { error = path + ": " + ec.message(); return false; }
    llvm::legacy::PassManager pm;
    if ((*tm)->addPassesToEmitFile(pm, out, nullptr, llvm::CodeGenFileType::ObjectFile)) {
        error = "hedef object dosyası üretemiyor";
        return false;
    }
    pm.run(*mod);
    out.flush();
    return true;
}

void *Jit::lookup(const std::string &name, std::string &error) {
    auto sym = impl_->jit->lookup(name);
    if (!sym) { error = errStr(sym.takeError()); return nullptr; }
    return sym->toPtr<void *>();
}

} // namespace saqut::backend
