// saqut: LightIR backend driver
//
//   saqut run  <file.lir> [options]   parse the .lir file, JIT it, run @main
//   saqut fmt  <file.lir>             parse and print in canonical form
//   saqut test [options]              built-in backend tests (+ print/parse round trip)
//
// options: -O0..-O3  --dump-lir  --dump-llvm  --debug  --time
//
// `.sqt` programs go through the frontend (`saqut <file.sqt>`, `saqut run <file.sqt>`); the backend
// tests use lir::Builder and hand-written .lir and .hir files.

#include "runtime/Experiment.h"
#include "runtime/cycles.h"
#include "runtime/heap.h"
#include "backend/Jit.h"
#include "debugger/DebugAdapter.h"
#include "debugger/Debuggee.h"
#include "driver/DebugTests.h"
#include "driver/HeapTests.h"
#include "driver/HirDriver.h"
#include "driver/SqtDriver.h"
#include "language/LanguageServer.h"
#include "lightir/Builder.h"
#include "lightir/Parser.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <thread>
#include <unistd.h>
#include <vector>

using namespace saqut;
using namespace saqut::lir;

// ================================================================ basic tests

// with --debug the tests attach locations to a fake source file (test.saq)
static unsigned gSrc = 0;

// i64 fib(i64 n) { return n < 2 ? n : fib(n-1) + fib(n-2); }   (test.saq lines 1-3)
static void buildFib(Module &m) {
    Builder b(m);
    auto *t = &m.types;
    auto *f = m.addFunction("fib", t->i64(), {t->i64()});
    f->arg(0)->name = "n";
    f->loc = {gSrc, 1, 1};
    auto *entry = f->addBlock("entry"), *base = f->addBlock("base"), *rec = f->addBlock("rec");

    b.setInsertPoint(entry);
    b.setLoc(gSrc, 2, 5);
    b.condBr(b.icmp(Pred::SLT, f->arg(0), b.i64(2), "small"), base, rec);

    b.setInsertPoint(base);
    b.ret(f->arg(0));

    b.setInsertPoint(rec);
    b.setLoc(gSrc, 3, 5);
    auto *a = b.call(f, {b.sub(f->arg(0), b.i64(1))}, "a");
    auto *c = b.call(f, {b.sub(f->arg(0), b.i64(2))}, "b");
    b.ret(b.add(a, c, "r"));
    b.clearLoc();
}

// i64 sum(noalias readonly ptr data, i64 n)
static void buildSum(Module &m) {
    Builder b(m);
    auto *t = &m.types;
    auto *f = m.addFunction("sum_i64", t->i64(), {t->ptr(), t->i64()});
    f->arg(0)->name = "data";
    f->arg(1)->name = "n";
    f->paramAttrs[0] = {.noAlias = true, .nonNull = true, .readOnly = true, .noCapture = true};
    f->attrs = FnAttr::ReadOnly;
    auto *entry = f->addBlock("entry"), *loop = f->addBlock("loop"), *exit = f->addBlock("exit");

    b.setInsertPoint(entry);
    auto *i = b.var(t->i64(), "i", b.i64(0));
    auto *s = b.var(t->i64(), "s", b.i64(0));
    b.condBr(b.icmp(Pred::SGT, f->arg(1), b.i64(0)), loop, exit);

    b.setInsertPoint(loop);
    auto *p = b.gep(t->i64(), f->arg(0), {i}, "p");
    b.assign(s, b.add(s, b.load(t->i64(), p, "x")));
    b.assign(i, b.add(i, b.i64(1)));
    b.condBr(b.icmp(Pred::SLT, i, f->arg(1)), loop, exit, BranchHint::Likely);

    b.setInsertPoint(exit);
    b.ret(s);
}

// dec invoice(dec price, i64 qty, dec taxRate) { return price * qty * (1 + taxRate); }
static void buildDecimal(Module &m) {
    Builder b(m);
    auto *t = &m.types;
    {
        auto *f = m.addFunction("invoice", t->dec(), {t->dec(), t->i64(), t->dec()});
        b.setInsertPoint(f->addBlock("entry"));
        auto *sub = b.dmul(f->arg(0), b.intToDec(f->arg(1)), "subtotal");
        auto *k = b.dadd(b.dec("1"), f->arg(2), "k");
        b.ret(b.dmul(sub, k, "total"));
    }
    {
        auto *f = m.addFunction("split", t->dec(), {t->dec(), t->i64()});
        b.setInsertPoint(f->addBlock("entry"));
        b.ret(b.ddiv(f->arg(0), b.intToDec(f->arg(1)), "share"));
    }
    {
        auto *f = m.addFunction("dec_floor", t->i64(), {t->dec()});
        b.setInsertPoint(f->addBlock("entry"));
        b.ret(b.decToInt(f->arg(0), t->i64()));
    }
}

// ================================================================ new features

// switch + local variable (alloca + dbg.declare)
// i64 classify(i64 x) { switch x { 0 -> 10, 1 -> 20, 5 -> 50, _ -> -1 } }
static void buildSwitch(Module &m) {
    Builder b(m);
    auto *t = &m.types;
    auto *f = m.addFunction("classify", t->i64(), {t->i64()});
    f->arg(0)->name = "x";
    f->loc = {gSrc, 10, 1};
    auto *entry = f->addBlock("entry"), *c0 = f->addBlock("c0"), *c1 = f->addBlock("c1"),
         *c5 = f->addBlock("c5"), *def = f->addBlock("default"), *done = f->addBlock("done");
    b.setInsertPoint(entry);
    b.setLoc(gSrc, 11, 3);
    auto *res = b.var(t->i64(), "result"); // $variable: automatically a DWARF local variable
    auto *sw = b.switch_(f->arg(0), def);
    sw->addCase(b.i64(0), c0);
    sw->addCase(b.i64(1), c1);
    sw->addCase(b.i64(5), c5);
    for (auto [bb, v] : {std::pair{c0, 10}, {c1, 20}, {c5, 50}, {def, -1}}) {
        b.setInsertPoint(bb);
        b.assign(res, b.i64(v));
        b.br(done);
    }
    b.setInsertPoint(done);
    b.ret(res);
    b.clearLoc();
}

// checked addition: returns INT64_MIN on overflow
static void buildChecked(Module &m) {
    Builder b(m);
    auto *t = &m.types;
    auto *f = m.addFunction("checked_add", t->i64(), {t->i64(), t->i64()});
    auto *entry = f->addBlock("entry"), *ok = f->addBlock("ok"), *ovf = f->addBlock("overflow");
    b.setInsertPoint(entry);
    auto *sum = b.var(t->i64(), "sum");
    auto *r = b.intrinsic(Intrin::SAddOv, {f->arg(0), f->arg(1)}, "r");
    b.assign(sum, b.extractValue(r, {0}));
    b.condBr(b.extractValue(r, {1}, "of"), ovf, ok, BranchHint::Unlikely);
    b.setInsertPoint(ok);
    b.ret(sum);
    b.setInsertPoint(ovf);
    b.ret(b.i64(INT64_MIN));
}

// atomic: void atomic_inc(ptr counter, i64 n) { for n: counter.fetch_add(1, relaxed) }
//         i1 cas(ptr p, i64 expected, i64 desired)
static void buildAtomics(Module &m) {
    Builder b(m);
    auto *t = &m.types;
    {
        auto *f = m.addFunction("atomic_inc", t->voidTy(), {t->ptr(), t->i64()});
        auto *entry = f->addBlock("entry"), *loop = f->addBlock("loop"), *exit = f->addBlock("exit");
        b.setInsertPoint(entry);
        auto *i = b.var(t->i64(), "i", b.i64(0));
        b.condBr(b.icmp(Pred::SGT, f->arg(1), b.i64(0)), loop, exit);
        b.setInsertPoint(loop);
        b.atomicRMW(RMWOp::Add, f->arg(0), b.i64(1), Ordering::Relaxed);
        b.assign(i, b.add(i, b.i64(1)));
        b.condBr(b.icmp(Pred::SLT, i, f->arg(1)), loop, exit);
        b.setInsertPoint(exit);
        b.ret();
    }
    {
        auto *f = m.addFunction("cas", t->i1(), {t->ptr(), t->i64(), t->i64()});
        b.setInsertPoint(f->addBlock("entry"));
        auto *r = b.cmpXchg(f->arg(0), f->arg(1), f->arg(2), Ordering::AcqRel);
        b.ret(b.extractValue(r, {1}));
    }
}

// function table (global constant) + indirect call
// i64 apply(i64 idx, i64 v) { return TABLE[idx](v); }   TABLE = [square, twice]
static void buildIndirect(Module &m) {
    Builder b(m);
    auto *t = &m.types;
    auto *fnT = t->funcTy(t->i64(), {t->i64()});
    auto *sq = m.addFunction("square", t->i64(), {t->i64()}, Linkage::Internal);
    b.setInsertPoint(sq->addBlock("entry"));
    b.ret(b.mul(sq->arg(0), sq->arg(0)));
    auto *tw = m.addFunction("twice", t->i64(), {t->i64()}, Linkage::Internal);
    b.setInsertPoint(tw->addBlock("entry"));
    b.ret(b.add(tw->arg(0), tw->arg(0)));

    auto *table = m.addGlobal("TABLE", t->arrayTy(t->ptr(), 2), true);
    table->elems = {b.funcAddr(sq), b.funcAddr(tw)};

    auto *f = m.addFunction("apply", t->i64(), {t->i64(), t->i64()});
    b.setInsertPoint(f->addBlock("entry"));
    auto *slot = b.gep(t->arrayTy(t->ptr(), 2), table, {b.i64(0), f->arg(0)});
    auto *fp = b.load(t->ptr(), slot, "fp");
    b.ret(b.callIndirect(fnT, fp, {f->arg(1)}));
}

// intrinsics
static void buildIntrinsics(Module &m) {
    Builder b(m);
    auto *t = &m.types;
    {
        auto *f = m.addFunction("popcnt", t->i64(), {t->i64()});
        f->attrs = FnAttr::ReadNone;
        b.setInsertPoint(f->addBlock("entry"));
        b.ret(b.intrinsic(Intrin::Ctpop, {f->arg(0)}));
    }
    {   // hypot_fma(a, b) = sqrt(fma(a, a, b*b))
        auto *f = m.addFunction("hypot_fma", t->f64(), {t->f64(), t->f64()});
        b.setInsertPoint(f->addBlock("entry"));
        auto *bb = b.fmul(f->arg(1), f->arg(1));
        b.ret(b.intrinsic(Intrin::Sqrt, {b.intrinsic(Intrin::Fma, {f->arg(0), f->arg(0), bb})}));
    }
    {   // void copy(ptr dst, ptr src, i64 n)
        auto *f = m.addFunction("copy", t->voidTy(), {t->ptr(), t->ptr(), t->i64()});
        b.setInsertPoint(f->addBlock("entry"));
        b.intrinsic(Intrin::Memcpy, {f->arg(0), f->arg(1), f->arg(2)});
        b.ret();
    }
}

// host function (FFI foundation) + global string + syscall escape hatch
static void buildHost(Module &m, bool x86) {
    Builder b(m);
    auto *t = &m.types;
    auto *hostWrite = m.addFunction("host_write", t->i64(), {t->ptr(), t->i64()}, Linkage::Extern);
    auto *msg = m.addString("MSG", "  (hello from JIT code through host_write)\n");
    {
        auto *f = m.addFunction("hello", t->i64(), {});
        b.setInsertPoint(f->addBlock("entry"));
        b.ret(b.call(hostWrite, {msg, b.i64((int64_t)msg->bytes.size())}));
    }
    {
        auto *f = m.addFunction("sys_getpid", t->i64(), {});
        b.setInsertPoint(f->addBlock("entry"));
        b.ret(b.syscall(b.i64(x86 ? 39 : 172), {}));
    }
}

// shadow stack: i64 gc_demo(ptr ctx, ptr cb, ptr a, ptr b)
//   gcroot[0] = a; gcroot[1] = b; cb(ctx); return ptrtoint(gcroot[1])
static void buildGc(Module &m) {
    Builder b(m);
    auto *t = &m.types;
    auto *f = m.addFunction("gc_demo", t->i64(), {t->ptr(), t->ptr(), t->ptr(), t->ptr()});
    f->gcSlots = 2;
    f->gcCtxArg = 0;
    b.setInsertPoint(f->addBlock("entry"));
    b.gcRootStore(0, f->arg(2));
    b.gcRootStore(1, f->arg(3));
    b.callIndirect(t->funcTy(t->voidTy(), {t->ptr()}), f->arg(1), {f->arg(0)});
    b.ret(b.ptrToInt(b.gcRootLoad(1)));
}

// ================================================================ host side

static int64_t host_write(const char *p, int64_t n) { return (int64_t)fwrite(p, 1, (size_t)n, stdout); }

struct TaskCtx { GcFrameLayout *top = nullptr; };
static int gcSeenCount = -1;
static bool gcRootsOk = false;
static void *gcA, *gcB;
static void gcCallback(TaskCtx *ctx) { // "GC" safepoint: walk the chain
    auto *fr = ctx->top;
    gcSeenCount = fr ? (int)fr->count : -1;
    gcRootsOk = fr && fr->roots[0] == gcA && fr->roots[1] == gcB && fr->prev == nullptr;
}

static int failures = 0;
template <typename T> static void check(const char *what, T got, T want, const std::string &shown) {
    bool ok = got == want;
    failures += !ok;
    std::printf("  [%s] %-30s = %s\n", ok ? "OK  " : "FAIL", what, shown.c_str());
}
static void checkTrue(const char *what, bool ok, const std::string &shown = "") {
    failures += !ok;
    std::printf("  [%s] %-30s %s\n", ok ? "OK  " : "FAIL", what, shown.c_str());
}

// ================================================================ running .lir

// Host functions that .lir code may use (declared with declare)
static void host_print_i64(int64_t v) { std::printf("%lld\n", (long long)v); }
static void host_print_f64(double v) { std::printf("%.17g\n", v); }
static void host_print_dec(i128 v) { std::printf("%s\n", formatDecimal(v).c_str()); }
static void host_print_str(const char *p, int64_t n) { std::fwrite(p, 1, (size_t)n, stdout); }

static bool readFile(const char *path, std::string &out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::stringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return true;
}

static std::unique_ptr<Module> loadLir(const char *path, bool debugLines) {
    std::string text, err;
    if (!readFile(path, text)) { std::fprintf(stderr, "saqut: %s could not be read\n", path); return nullptr; }
    ParseOptions po;
    std::string base = path;
    if (auto s = base.find_last_of('/'); s != std::string::npos) base = base.substr(s + 1);
    po.moduleName = base;
    po.lirLinesAsDebug = debugLines;
    po.filePath = path;
    auto m = parse(text, po, err);
    if (!m) { std::fprintf(stderr, "%s:%s\n", path, err.c_str()); return nullptr; }
    if (auto errs = verify(*m); !errs.empty()) {
        for (auto &e : errs) std::fprintf(stderr, "%s:%s\n", path, e.c_str());
        return nullptr;
    }
    return m;
}

static int runLir(const char *path, const backend::JitOptions &opts, bool dumpLIR, bool timing) {
    auto t0 = std::chrono::steady_clock::now();
    auto m = loadLir(path, opts.debugger);
    if (!m) return 1;
    if (dumpLIR) std::fputs(print(*m).c_str(), stdout);

    Function *mainFn = m->getFunction("main");
    if (!mainFn || mainFn->isDeclaration() || !mainFn->args.empty()) {
        std::fprintf(stderr, "saqut: %s has no parameterless @main definition\n", path);
        return 1;
    }
    Type *rt = mainFn->retType;

    std::string err;
    auto jit = backend::Jit::create(opts, err);
    bool ok = jit && jit->defineHost("host_print_i64", (void *)&host_print_i64, err) &&
              jit->defineHost("host_print_f64", (void *)&host_print_f64, err) &&
              jit->defineHost("host_print_dec", (void *)&host_print_dec, err) &&
              jit->defineHost("host_print_str", (void *)&host_print_str, err) && jit->add(*m, err);
    void *fp = ok ? jit->lookup("main", err) : nullptr;
    if (!fp) { std::fprintf(stderr, "saqut: %s\n", err.c_str()); return 1; }
    auto t1 = std::chrono::steady_clock::now();

    int code = 0;
    std::string shown;
    if (rt->isVoid()) reinterpret_cast<void (*)()>(fp)();
    else if (rt->isInt() && rt->bits <= 64) {
        int64_t r = rt->bits <= 32 ? reinterpret_cast<int32_t (*)()>(fp)() : reinterpret_cast<int64_t (*)()>(fp)();
        code = (int)r;
        shown = std::to_string(r);
    } else if (rt->isDec()) shown = formatDecimal(reinterpret_cast<i128 (*)()>(fp)());
    else if (rt->isFloat() && rt->bits == 64) shown = std::to_string(reinterpret_cast<double (*)()>(fp)());
    else { std::fprintf(stderr, "saqut: @main return type is not supported: %s\n", rt->str().c_str()); return 1; }
    auto t2 = std::chrono::steady_clock::now();
    std::fflush(stdout);

    if (timing) {
        auto ms = [](auto a, auto b) { return std::chrono::duration<double, std::milli>(b - a).count(); };
        std::fprintf(stderr, "[saqut] parse+compile: %.1f ms, run: %.1f ms%s%s\n", ms(t0, t1), ms(t1, t2),
                     shown.empty() ? "" : ", @main = ", shown.c_str());
    }
    return code;
}

static int fmtLir(const char *path) {
    auto m = loadLir(path, false);
    if (!m) return 1;
    std::fputs(print(*m).c_str(), stdout);
    return 0;
}

static int runTests(backend::JitOptions opts, bool dumpLIR);

int main(int argc, char **argv) {
    if (argc >= 2 && !std::strcmp(argv[1], "lsp")) return language::runLanguageServer();
    if (argc >= 2 && !std::strcmp(argv[1], "dap")) return debugger::runDebugAdapter();
    if (int code = 0; debugger::runDebuggeeIfRequested(argc, argv, code))
        return code;
    backend::JitOptions opts;
    bool dumpLIR = false, timing = false, dumpHir = false;
    std::string cmd = "test";
    const char *file = nullptr, *outPath = nullptr;
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--no-rc-opt")) opts.rcOpt = false;
        else if (!std::strcmp(argv[i], "-o") && i + 1 < argc) outPath = argv[++i];
        else if (!std::strcmp(argv[i], "-g")) opts.debugger = true;
        else if (!std::strcmp(argv[i], "--dump-lir")) dumpLIR = true;
        else if (!std::strcmp(argv[i], "--dump-hir")) dumpHir = true;
        else if (!std::strcmp(argv[i], "--dump-hir-opt")) opts.dumpHirOptimized = true;
        else if (!std::strcmp(argv[i], "--dump-llvm")) opts.dumpLLVM = true;
        else if (!std::strcmp(argv[i], "--dump-cycles")) opts.dumpCycles = true;
        else if (!std::strcmp(argv[i], "--debug")) opts.debugger = true;
        else if (!std::strcmp(argv[i], "--time")) timing = true;
        else if (!std::strncmp(argv[i], "--preempt=", 10)) {
            if (!std::strcmp(argv[i] + 10, "off")) rt::setPreemptDisabled(true);
            else if (std::strcmp(argv[i] + 10, "on") != 0) { std::fprintf(stderr, "saqut: --preempt expects on or off\n"); return 2; }
        } else if (!std::strncmp(argv[i], "--cycles=", 9)) {
            const char *mode = argv[i] + 9;
            if (!std::strcmp(mode, "auto")) rt::setCycleMode(rt::CycleMode::Auto);
            else if (!std::strcmp(mode, "manual")) rt::setCycleMode(rt::CycleMode::Manual);
            else if (!std::strcmp(mode, "off")) rt::setCycleMode(rt::CycleMode::Off);
            else if (!std::strcmp(mode, "none-exp")) rt::setCyclesDisabled(true); // hidden: measurement only
            else { std::fprintf(stderr, "saqut: --cycles expects auto, manual or off\n"); return 2; }
        }
        else if (!std::strcmp(argv[i], "--alloc=malloc")) rt::heapSetMallocMode(true); // hidden: one malloc per block
#ifdef SAQUT_EXPERIMENT
        else if (!std::strcmp(argv[i], "--rc-count")) { // T-0 experiment (hidden)
            experiment::state().countRc = true;
            experiment::state().special = true;
            std::atexit(experiment::printCounters);
        } else if (!std::strcmp(argv[i], "--alloc=fast")) {
            if (!experiment::openFastAllocator((size_t)64 << 30)) {
                std::fprintf(stderr, "saqut: could not reserve the fast allocator region\n");
                return 2;
            }
        } else if (!std::strcmp(argv[i], "--perf-map")) {
            experiment::state().perfMap = true;
        } else if (!std::strncmp(argv[i], "--norc=", 7)) {
            experiment::state().noRc = true;
            experiment::state().special = true;
            if (!experiment::openRegion((size_t)std::strtoull(argv[i] + 7, nullptr, 10))) {
                std::fprintf(stderr, "saqut: could not map the norc region\n");
                return 2;
            }
            std::atexit(experiment::printCounters);
        }
#endif
        else if (argv[i][0] == '-' && argv[i][1] == 'O' && argv[i][2] >= '0' && argv[i][2] <= '3') opts.optLevel = argv[i][2] - '0';
        else if (!std::strcmp(argv[i], "-h") || !std::strcmp(argv[i], "--help")) {
            std::puts("saqut v2 (HeavyIR + LightIR backend)\n\n"
                      "  saqut run   <file.hir|.lir> [options]      parse, JIT, run @main\n"
                      "  saqut <file.sqt>                           compile and run a source file (--dump-hir / --dump-hir-opt print the HeavyIR before / after rc-opt)\n"
                      "  saqut fmt   <file.hir|.lir>                parse and print in canonical form\n"
                      "  saqut lower <file.hir>                     print the lowered LightIR\n"
                      "  saqut build <file.hir> [-o output] [-g]    AOT: executable (-g: DWARF)\n"
                      "  saqut test  [options]                      all tests\n\n"
                      "options: -O0..-O3  --dump-lir  --dump-llvm  --debug (gdb, .lir lines)  --time\n"
                      "         --cycles=auto|manual|off (cycle collector; default auto)\n"
                      "         --no-rc-opt (turn off the HeavyIR rc-opt pass; it only runs at -O1+ anyway)");
            return 0;
        } else if (argv[i][0] == '-') { std::fprintf(stderr, "saqut: unknown option %s\n", argv[i]); return 2; }
        else if (i == 1) cmd = argv[i];
        else if (!file) file = argv[i];
        else { std::fprintf(stderr, "saqut: extra argument %s\n", argv[i]); return 2; }
    }
    std::string fileShorthand;
    // `saqut main.sqt` is shorthand for `saqut run main.sqt`
    if (!file && cmd.size() > 4 && cmd.compare(cmd.size() - 4, 4, ".sqt") == 0) {
        fileShorthand = cmd;
        file = fileShorthand.c_str();
        cmd = "run";
    }
#ifdef SAQUT_EXPERIMENT
    if (cmd == "fastalloctest") return experiment::fastAllocatorSelfTest() ? 1 : 0;
#endif
    if (cmd == "sqttest") return driver::sqtTests(opts) ? 1 : 0;
    if (cmd == "test") return runTests(opts, dumpLIR);
    if (cmd == "hirtest") return driver::hirTests(opts) ? 1 : 0; // only tests/hir, tests/neg-hir, tests/rcopt
    if ((cmd == "run" || cmd == "fmt" || cmd == "lower" || cmd == "build") && !file) {
        std::fprintf(stderr, "saqut: %s needs a .hir/.lir file\n", cmd.c_str());
        return 2;
    }
    if (file && cmd == "run" && std::strlen(file) > 4 && !std::strcmp(file + std::strlen(file) - 4, ".sqt"))
        return driver::sqtRun(file, opts, dumpLIR, timing, dumpHir);
    bool hir = std::string(file ? file : "").size() > 4 && std::string(file).substr(std::strlen(file) - 4) == ".hir";
    if (cmd == "run") return hir ? driver::hirRun(file, opts, dumpLIR, timing) : runLir(file, opts, dumpLIR, timing);
    if (cmd == "fmt") return hir ? driver::hirFmt(file) : fmtLir(file);
    if (cmd == "lower" && hir) return driver::hirLower(file);
    if (cmd == "build" && hir) return driver::hirBuild(file, opts, outPath);
    std::fprintf(stderr, "saqut: unknown command '%s' (run/fmt/test)\n", cmd.c_str());
    return 2;
}

// .lir file tests:
//   examples/*.lir   -> must parse, verify, and print -> parse -> print must be identical
//   tests/neg/*.lir  -> first line "; ERROR: <expected text>"; that error must be produced (including line:column)
static int lirFileTests() {
    namespace fs = std::filesystem;
    int fails = 0, count = 0;
    auto files = [](const fs::path &dir) {
        std::vector<fs::path> v;
        if (fs::exists(dir))
            for (auto &e : fs::directory_iterator(dir))
                if (e.path().extension() == ".lir") v.push_back(e.path());
        std::sort(v.begin(), v.end());
        return v;
    };
    auto check = [&](bool ok, const std::string &what, const std::string &detail) {
        ++count;
        fails += !ok;
        if (!ok) std::printf("  [FAIL] %s\n         %s\n", what.c_str(), detail.c_str());
    };
    // first error: a parse error or the verifier's first message
    auto firstError = [](const std::string &text, const std::string &name, std::unique_ptr<Module> &out) {
        ParseOptions po;
        po.moduleName = name;
        std::string err;
        out = parse(text, po, err);
        if (!out) return err;
        auto errs = verify(*out);
        return errs.empty() ? std::string() : errs[0];
    };

    for (auto &path : files(fs::path(SAQUT_SOURCE_DIR) / "examples")) {
        std::string text;
        readFile(path.c_str(), text);
        std::unique_ptr<Module> m;
        std::string e = firstError(text, path.filename(), m);
        if (!e.empty()) { check(false, path.filename().string(), e); continue; }
        std::string t1 = print(*m), perr;
        ParseOptions po;
        po.moduleName = m->name;
        auto m2 = parse(t1, po, perr);
        check(m2 && print(*m2) == t1, path.filename().string() + " round trip", perr.empty() ? "text differs" : perr);
    }
    unsigned neg = 0;
    for (auto &path : files(fs::path(SAQUT_SOURCE_DIR) / "tests" / "neg")) {
        std::string text;
        readFile(path.c_str(), text);
        const std::string tag = "; ERROR: ";
        std::string want = text.rfind(tag, 0) == 0 ? text.substr(tag.size(), text.find('\n') - tag.size()) : "";
        std::unique_ptr<Module> m;
        std::string got = firstError(text, path.filename(), m);
        ++neg;
        check(!want.empty() && got.find(want) != std::string::npos, "negative: " + path.filename().string(),
              "expected: '" + want + "'  got: '" + (got.empty() ? "(no error)" : got) + "'");
    }
    std::printf("lir file tests: %d/%d passed (%u negative)\n", count - fails, count, neg);
    return fails;
}

static int runTests(backend::JitOptions opts, bool dumpLIR) {
    failures += lirFileTests();
    failures += driver::heapTests();
    failures += driver::hirTests(opts);
    failures += driver::debugTests(opts);
    failures += driver::sqtTests(opts);
    std::string err;
    auto t0 = std::chrono::steady_clock::now();
    auto jit = backend::Jit::create(opts, err);
    if (!jit) { std::fprintf(stderr, "saqut: %s\n", err.c_str()); return 1; }
    bool x86 = jit->hostTriple().rfind("x86_64", 0) == 0;

    Module m("saqut_test");
    if (opts.debugger) gSrc = m.addFile("/tmp/test.saq");
    buildFib(m);
    buildSum(m);
    buildDecimal(m);
    buildSwitch(m);
    buildChecked(m);
    buildAtomics(m);
    buildIndirect(m);
    buildIntrinsics(m);
    buildHost(m, x86);
    buildGc(m);

    if (auto errs = verify(m); !errs.empty()) {
        for (auto &e : errs) std::fprintf(stderr, "lir: %s\n", e.c_str());
        return 1;
    }
    if (dumpLIR) std::fputs(print(m).c_str(), stdout);

    // print -> parse -> print must give the same text
    {
        std::string text1 = print(m), perr;
        ParseOptions po;
        po.moduleName = m.name;
        auto m2 = parse(text1, po, perr);
        std::string text2 = m2 ? print(*m2) : "";
        if (!m2 || text1 != text2 || !verify(*m2).empty()) {
            std::fprintf(stderr, "lir round trip failed: %s\n", perr.c_str());
            if (m2) {
                std::ofstream("/tmp/lir_a.lir") << text1;
                std::ofstream("/tmp/lir_b.lir") << text2;
                std::fprintf(stderr, "  to see the difference: diff /tmp/lir_a.lir /tmp/lir_b.lir\n");
            }
            return 1;
        }
    }

    if (!jit->defineHost("host_write", (void *)&host_write, err) || !jit->add(m, err)) {
        std::fprintf(stderr, "saqut: %s\n", err.c_str());
        return 1;
    }

#define GET(var, sig, name)                                                       \
    auto var = jit->get<sig>(name, err);                                          \
    if (!var) { std::fprintf(stderr, "saqut: %s\n", err.c_str()); return 1; }
    GET(fib, int64_t (*)(int64_t), "fib");
    GET(sum, int64_t (*)(const int64_t *, int64_t), "sum_i64");
    GET(invoice, i128 (*)(i128, int64_t, i128), "invoice");
    GET(split, i128 (*)(i128, int64_t), "split");
    GET(decFloor, int64_t (*)(i128), "dec_floor");
    GET(classify, int64_t (*)(int64_t), "classify");
    GET(checkedAdd, int64_t (*)(int64_t, int64_t), "checked_add");
    GET(atomicInc, void (*)(int64_t *, int64_t), "atomic_inc");
    GET(cas, bool (*)(int64_t *, int64_t, int64_t), "cas");
    GET(apply, int64_t (*)(int64_t, int64_t), "apply");
    GET(popcnt, int64_t (*)(int64_t), "popcnt");
    GET(hypotFma, double (*)(double, double), "hypot_fma");
    GET(copy, void (*)(void *, const void *, int64_t), "copy");
    GET(hello, int64_t (*)(), "hello");
    GET(sysGetpid, int64_t (*)(), "sys_getpid");
    GET(gcDemo, int64_t (*)(TaskCtx *, void (*)(TaskCtx *), void *, void *), "gc_demo");
    auto t1 = std::chrono::steady_clock::now();

    std::printf("lir round trip: print -> parse -> print identical (OK)\n");
    std::printf("host     : %s / %s\n", jit->hostTriple().c_str(), jit->hostCPU().c_str());
    std::printf("compile  : %.1f ms (O%u%s)\n", std::chrono::duration<double, std::milli>(t1 - t0).count(),
                opts.optLevel, opts.debugger ? ", debug" : "");

    std::printf("\n-- basic\n");
    {
        auto f0 = std::chrono::steady_clock::now();
        int64_t r40 = fib(40);
        auto f1 = std::chrono::steady_clock::now();
        check("fib(40)", r40, (int64_t)102334155,
              std::to_string(r40) + "  (" + std::to_string(std::chrono::duration<double, std::milli>(f1 - f0).count()) + " ms)");
    }
    std::vector<int64_t> data(10'000'000);
    for (size_t i = 0; i < data.size(); ++i) data[i] = (int64_t)i;
    auto s0 = std::chrono::steady_clock::now();
    int64_t s = sum(data.data(), (int64_t)data.size());
    auto s1 = std::chrono::steady_clock::now();
    check("sum_i64(0..10M)", s, (int64_t)49999995000000,
          std::to_string(s) + "  (" + std::to_string(std::chrono::duration<double, std::milli>(s1 - s0).count()) + " ms)");

    std::printf("\n-- decimal\n");
    i128 price, tax, want, hundred, third, neg;
    parseDecimal("19.99", price);
    parseDecimal("0.18", tax);
    parseDecimal("70.7646", want);
    check("invoice(19.99, 3, 0.18)", invoice(price, 3, tax), want, formatDecimal(invoice(price, 3, tax)));
    parseDecimal("100", hundred);
    parseDecimal("33.333333333333333333", third);
    check("split(100, 3)", split(hundred, 3), third, formatDecimal(split(hundred, 3)));
    parseDecimal("-7.9", neg);
    check("dec_floor(-7.9)", decFloor(neg), (int64_t)-7, std::to_string(decFloor(neg)));

    std::printf("\n-- control flow\n");
    checkTrue("switch", classify(0) == 10 && classify(1) == 20 && classify(5) == 50 && classify(7) == -1,
              "0->10 1->20 5->50 7->-1");
    check("checked_add(1, 2)", checkedAdd(1, 2), (int64_t)3, "3");
    check("checked_add(MAX, 1) overflow", checkedAdd(INT64_MAX, 1), INT64_MIN, "INT64_MIN");
    checkTrue("function table + call_indirect", apply(0, 7) == 49 && apply(1, 7) == 14, "sq(7)=49 twice(7)=14");

    std::printf("\n-- atomic (4 thread)\n");
    int64_t counter = 0;
    {
        std::vector<std::thread> th;
        for (int i = 0; i < 4; ++i) th.emplace_back([&] { atomicInc(&counter, 1'000'000); });
        for (auto &x : th) x.join();
    }
    check("atomic_inc 4 x 1M", counter, (int64_t)4'000'000, std::to_string(counter));
    int64_t cell = 5;
    bool c1 = cas(&cell, 5, 9), c2 = cas(&cell, 5, 11);
    checkTrue("cmpxchg", c1 && !c2 && cell == 9, "5->9 succeeded, 5->11 failed");

    std::printf("\n-- intrinsic\n");
    check("ctpop(0xFF00FF)", popcnt(0xFF00FF), (int64_t)16, std::to_string(popcnt(0xFF00FF)));
    check("sqrt(fma(3,3,4*4))", hypotFma(3, 4), 5.0, std::to_string(hypotFma(3, 4)));
    char src[] = "copied", dst[16] = {};
    copy(dst, src, sizeof src);
    checkTrue("memcpy", !std::strcmp(dst, src), dst);

    std::printf("\n-- host / OS\n");
    int64_t wrote = hello();
    checkTrue("host_write (defineHost)", wrote > 0);
    check("syscall getpid", sysGetpid(), (int64_t)getpid(), std::to_string(sysGetpid()));

    std::printf("\n-- shadow stack\n");
    TaskCtx ctx;
    int objA, objB;
    gcA = &objA;
    gcB = &objB;
    int64_t r = gcDemo(&ctx, gcCallback, gcA, gcB);
    checkTrue("frame seen at the safepoint", gcSeenCount == 2 && gcRootsOk, "count=2, roots correct");
    checkTrue("chain restored on exit", ctx.top == nullptr && r == (int64_t)(intptr_t)gcB);

    std::printf("\n%s\n", failures ? "FAILED" : "all tests passed");
    return failures ? 1 : 0;
}
