// saqut: LightIR backend driver
//
//   saqut run  <file.lir> [options]   parse the .lir file, JIT it, run @main
//   saqut fmt  <file.lir>             parse and print in canonical form
//
// options: -O0..-O3  --dump-lir  --dump-llvm  --debug  --time
//
// `.sqt` programs go through the frontend (`saqut <file.sqt>`, `saqut run <file.sqt>`). The tests
// are a separate binary, saqut-tests (tests/runner/).

#include "runtime/Experiment.h"
#include "runtime/cycles.h"
#include "runtime/heap.h"
#include "support/CompilerMutation.h"
#include "backend/Jit.h"
#include "debugger/DebugAdapter.h"
#include "debugger/Debuggee.h"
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

static void printUsage() {
    std::puts("saqut v2 (HeavyIR + LightIR backend)\n\n"
              "  saqut run   <file.hir|.lir> [options]      parse, JIT, run @main\n"
              "  saqut <file.sqt>                           compile and run a source file (--dump-hir / --dump-hir-opt print the HeavyIR before / after rc-opt)\n"
              "  saqut fmt   <file.hir|.lir>                parse and print in canonical form\n"
              "  saqut lower <file.hir>                     print the lowered LightIR\n"
              "  saqut build <file.hir> [-o output] [-g]    AOT: executable (-g: DWARF)\n\n"
              "options: -O0..-O3  --dump-lir  --dump-llvm  --debug (gdb, .lir lines)  --time\n"
              "         --cycles=auto|manual|off (cycle collector; default auto)\n"
              "         --no-rc-opt (turn off the HeavyIR rc-opt pass; it only runs at -O1+ anyway)");
}

int main(int argc, char **argv) {
    if (argc >= 2 && !std::strcmp(argv[1], "lsp")) return language::runLanguageServer();
    if (argc >= 2 && !std::strcmp(argv[1], "dap")) return debugger::runDebugAdapter();
    if (int code = 0; debugger::runDebuggeeIfRequested(argc, argv, code))
        return code;
    backend::JitOptions opts;
    bool dumpLIR = false, timing = false, dumpHir = false;
    std::string cmd;
    const char *file = nullptr, *outPath = nullptr;
    std::vector<std::string> programArgs; // what stands after the first `--` (K-140)
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--")) {
            // mutation 384: a later `--` is swallowed as well
            for (++i; i < argc; ++i)
                if (compilerMutation() != 384 || std::strcmp(argv[i], "--") != 0)
                    programArgs.emplace_back(argv[i]);
        } else if (!std::strcmp(argv[i], "--no-rc-opt")) opts.rcOpt = false;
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
            printUsage();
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
    if (cmd.empty()) {
        printUsage();
        return 2;
    }
    if ((cmd == "run" || cmd == "fmt" || cmd == "lower" || cmd == "build") && !file) {
        std::fprintf(stderr, "saqut: %s needs a .hir/.lir file\n", cmd.c_str());
        return 2;
    }
    if (file && cmd == "run" && std::strlen(file) > 4 && !std::strcmp(file + std::strlen(file) - 4, ".sqt"))
        return driver::sqtRun(file, opts, dumpLIR, timing, dumpHir, programArgs);
    bool hir = std::string(file ? file : "").size() > 4 && std::string(file).substr(std::strlen(file) - 4) == ".hir";
    if (cmd == "run") return hir ? driver::hirRun(file, opts, dumpLIR, timing) : runLir(file, opts, dumpLIR, timing);
    if (cmd == "fmt") return hir ? driver::hirFmt(file) : fmtLir(file);
    if (cmd == "lower" && hir) return driver::hirLower(file);
    if (cmd == "build" && hir) return driver::hirBuild(file, opts, outPath);
    std::fprintf(stderr, "saqut: unknown command '%s' (run/fmt/lower/build/lsp/dap)\n", cmd.c_str());
    return 2;
}
