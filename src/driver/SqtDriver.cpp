// .sqt driver (issue #312): read -> parse (frontend) -> compile (type check + HeavyIR) -> rc-opt
// -> JIT. Errors are printed as `path:line:column: error: message [Code]` on stderr.
#include "driver/SqtDriver.h"

#include "compiler/Compiler.h"
#include "compiler/TestPrimitives.h"
#include "driver/HirDriver.h"
#include "driver/ModuleLoader.h"
#include "driver/StandardLibrary.h"
#include "frontend/Diagnostic.h"
#include "frontend/Parser.h"
#include "runtime/cycles.h"
#include "runtime/rt.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <set>
#include <sstream>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

namespace saqut::driver {

namespace fs = std::filesystem;

namespace {

// Each diagnostic is printed against the file its span points into.
void printDiagnostics(const frontend::DiagnosticSink &sink, const compiler::SourceSet &sources) {
    for (const frontend::Diagnostic &diagnostic : sink.diagnostics()) {
        const frontend::SourceFile *file = sources.fileById(diagnostic.span.file);
        if (file == nullptr)
            file = sources.fileById(0);
        std::fprintf(stderr, "%s\n", frontend::formatDiagnostic(diagnostic, *file).c_str());
    }
}

// Load, check and emit; the trees and the typed program are gone when the program runs. 0 and a
// module, or the exit code of a program that never runs.
int compileFile(const char *path, std::unique_ptr<hir::Module> &module) {
    frontend::DiagnosticSink sink;
    ModuleLoader loader(sink);
    if (!loader.load(path)) {
        std::fprintf(stderr, "saqut: cannot open file '%s': %s\n", path,
                     loader.entryError().c_str());
        return 2;
    }
    compiler::CheckedProgram checked =
        compiler::checkProgram(loader.takeSources(), std::move(sink));
    printDiagnostics(checked.diagnostics(), checked.sources());
    if (checked.hasErrors())
        return 1;
    frontend::DiagnosticSink internal;
    module = compiler::emitProgram(checked, internal);
    printDiagnostics(internal, checked.sources());
    return module == nullptr ? 1 : 0;
}

} // namespace

int sqtRun(const char *path, const backend::JitOptions &options, bool dumpLIR, bool timing,
           bool dumpHir) {
    std::unique_ptr<hir::Module> module;
    if (int code = compileFile(path, module))
        return code; // the program never runs when there is a compile error
    if (dumpHir) {
        std::fputs(hir::print(*module).c_str(), stdout);
        std::fflush(stdout);
    }
    applyRcOpt(*module, options);
    if (options.dumpHirOptimized) {
        std::fputs(hir::print(*module).c_str(), stdout);
        std::fflush(stdout);
    }
    return runModule(*module, options, dumpLIR, timing, {});
}

int sqtDebugRun(const char *path, const std::vector<std::string> &arguments,
                void (*beforeMain)()) {
    std::unique_ptr<hir::Module> module;
    if (int code = compileFile(path, module))
        return code;
    backend::JitOptions options;
    options.optLevel = 0;
    options.debugger = true;
    return runModuleForDebugger(*module, options, arguments, beforeMain);
}

// ================================================================ tests

namespace {

struct Expectations {
    std::vector<std::string> output;
    std::vector<std::string> errors;
    std::string panic;
    std::string panicAt; // `// PANIC_AT: file.sqt:line:col`: where the panic is reported
    int exitCode = 0;
    bool exitGiven = false;
    // `// NO_CALLS: @sqt.main`: the optimized LLVM IR of that function calls no `sqt.*` function
    // (generated helpers such as the `as` conversions are inlined; runtime calls are allowed).
    std::vector<std::string> noCalls;
    // `// NO_LOOP_LOADS: @sqt.fill`: in the optimized LLVM IR of that function no loop contains a
    // `load ptr` or `load i64` (the array header fields: data pointer, length), so the data pointer
    // of an array is loaded once, outside the write loop. Use int/uint element types in such tests.
    std::vector<std::string> noLoopLoads;
    // `// NO_FUNCTION: .trim(`: the optimized LLVM IR defines no function whose header contains
    // this text (a std function nothing calls is not compiled).
    std::vector<std::string> noFunctions;
    // `// CYCLES: auto|manual|off`: the cycle collector mode (docs/ADR.md ADR-1); default auto.
    std::string cycles;
    long polls = -1;   // `// POLLS: n`: safepoints run in counting mode; the program must take
                       // exactly n slow paths
    long maxRssMb = 0; // `// MAX_RSS_MB: n`: peak resident set of the run (not under ASan, which
                       // has its own leak check, or TSan, whose shadow memory counts)
    bool preemptOff =
        false; // `// PREEMPT: off`: no safepoints (tests of the optimizer's alias classes)
    // `// MAY_CYCLE: Name yes|no`: the cycle analysis verdict for a concrete heap type
    // (`--dump-cycles`).
    std::vector<std::string> mayCycle;
    // `// NO_RUNTIME_CALL: rt_name` / `// RUNTIME_CALL: rt_name`: the optimized LLVM IR of the
    // whole program has (or has no) `call` of that runtime function.
    std::vector<std::string> noRuntimeCall, runtimeCall;
    // `// STDERR: text`: stderr contains the text. `// DEBUG: on`: run with runtime debug checking.
    std::vector<std::string> stderrHas;
    bool debug = false;
    // `// PANIC_LINE: text` / `// PANIC_LINE*n: text`: the lines of stderr that contain `panic: `
    // are exactly these (in any order), each written n times. Such a program also runs with debug
    // checking: the line of a thread panic does not depend on the mode (K-128).
    std::vector<std::string> panicLines;
    // `// ANY_ORDER`: the language does not fix the order of the lines; with several workers they
    // are compared sorted (with one worker always exactly).
    bool anyOrder = false;
    // `// NO_LEAK`: the leak counter must be zero although threads died of a panic (in the other
    // programs it is not checked then: a dead thread may leak what only its frames held, K-127).
    bool noLeak = false;
    // `// PARALLEL`: the program can only finish with several workers, so it runs with 4 only.
    bool parallel = false;
};

Expectations readExpectations(const std::string &text) {
    Expectations expected;
    std::istringstream stream(text);
    std::string line;
    auto tag = [&](const char *name, std::string &value) {
        size_t length = std::strlen(name);
        if (line.compare(0, length, name) != 0)
            return false;
        value = line.substr(length);
        return true;
    };
    while (std::getline(stream, line)) {
        std::string value;
        if (tag("// OUTPUT: ", value))
            expected.output.push_back(value);
        else if (line == "// OUTPUT:")
            expected.output.push_back("");
        else if (tag("// ERROR: ", value))
            expected.errors.push_back(value);
        else if (tag("// PANIC: ", value))
            expected.panic = value;
        else if (tag("// PANIC_AT: ", value))
            expected.panicAt = value;
        else if (tag("// NO_CALLS: @", value))
            expected.noCalls.push_back(value);
        else if (tag("// NO_FUNCTION: ", value))
            expected.noFunctions.push_back(value);
        else if (tag("// NO_LOOP_LOADS: @", value))
            expected.noLoopLoads.push_back(value);
        else if (tag("// NO_RUNTIME_CALL: ", value))
            expected.noRuntimeCall.push_back(value);
        else if (tag("// RUNTIME_CALL: ", value))
            expected.runtimeCall.push_back(value);
        else if (tag("// MAY_CYCLE: ", value))
            expected.mayCycle.push_back(value);
        else if (tag("// CYCLES: ", value))
            expected.cycles = value;
        else if (tag("// POLLS: ", value))
            expected.polls = std::stol(value);
        else if (tag("// MAX_RSS_MB: ", value))
            expected.maxRssMb = std::stol(value);
        else if (tag("// PREEMPT: ", value))
            expected.preemptOff = value == "off";
        else if (tag("// STDERR: ", value))
            expected.stderrHas.push_back(value);
        else if (tag("// PANIC_LINE: ", value))
            expected.panicLines.push_back(value);
        else if (tag("// PANIC_LINE*", value)) {
            size_t colon = value.find(": ");
            for (int i = 0; i < std::stoi(value); ++i)
                expected.panicLines.push_back(value.substr(colon + 2));
        } else if (line == "// PARALLEL")
            expected.parallel = true;
        else if (line == "// NO_LEAK")
            expected.noLeak = true;
        else if (line == "// ANY_ORDER")
            expected.anyOrder = true;
        else if (tag("// DEBUG: ", value))
            expected.debug = value == "on";
        else if (tag("// EXIT: ", value)) {
            expected.exitCode = std::stoi(value);
            expected.exitGiven = true;
        }
    }
    return expected;
}

struct RunResult {
    int code = 0;
    std::string out, err;
    long peakRssMb = 0;
};

// Each program runs in its own process: a panic ends the process and the leak counter starts clean.
RunResult runIsolated(const std::string &path, const backend::JitOptions &options,
                      const std::string &cycles = "", bool countPolls = false, int workers = 1,
                      bool noLeak = false) {
    std::FILE *outFile = std::tmpfile(), *errFile = std::tmpfile();
    std::fflush(stdout);
    std::fflush(stderr);
    pid_t child = fork();
    if (child == 0) {
        dup2(fileno(outFile), 1);
        dup2(fileno(errFile), 2);
        if (cycles == "off")
            rt::setCycleMode(rt::CycleMode::Off);
        else if (cycles == "manual")
            rt::setCycleMode(rt::CycleMode::Manual);
        rt::setLockChecks(true);
        rt::setStrictLeaks(noLeak);
        setenv("SAQUT_WORKERS", std::to_string(workers).c_str(), 1);
#ifdef SAQUT_TSAN_BUILD
        alarm(600); // ThreadSanitizer is many times slower
#elif defined(SAQUT_ASAN_BUILD)
        alarm(120); // 100000 threads take 25 s under AddressSanitizer
#else
        alarm(30); // a program that hangs fails on its own instead of stalling the whole suite
#endif
        if (countPolls)
            rt::setPreemptPollCounting(true);
        int code = sqtRun(path.c_str(), options, false, false);
        if (countPolls)
            std::fprintf(stderr, "[polls] %ld\n", (long)rt::preemptPollCount());
        std::fflush(stdout);
        std::fflush(stderr);
        _exit(code);
    }
    int status = 0;
    struct rusage usage{};
    wait4(child, &status, 0, &usage);
    auto slurp = [](std::FILE *file) {
        std::string text;
        std::fseek(file, 0, SEEK_SET);
        char chunk[4096];
        size_t count;
        while ((count = std::fread(chunk, 1, sizeof chunk, file)) > 0)
            text.append(chunk, count);
        std::fclose(file);
        return text;
    };
    RunResult result;
    result.code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    result.out = slurp(outFile);
    result.err = slurp(errFile);
    result.peakRssMb = usage.ru_maxrss / 1024;
    return result;
}

std::vector<std::string> splitLines(const std::string &text) {
    std::vector<std::string> lines;
    std::istringstream stream(text);
    std::string line;
    while (std::getline(stream, line))
        lines.push_back(line);
    return lines;
}

// The `call` lines of one function in the textual LLVM IR; empty and `found = false` when there is
// no such function.
std::vector<std::string> sqtCallLines(const std::string &ir, const std::string &function,
                                      bool &found) {
    std::vector<std::string> calls;
    std::string header = "@" + function + "(";
    size_t at = 0;
    found = false;
    while ((at = ir.find("define ", at)) != std::string::npos) {
        size_t lineEnd = ir.find('\n', at);
        size_t bodyEnd = ir.find("\n}", lineEnd);
        if (bodyEnd == std::string::npos)
            bodyEnd = ir.size();
        if (ir.substr(at, lineEnd - at).find(header) != std::string::npos) {
            found = true;
            for (const std::string &line : splitLines(ir.substr(lineEnd, bodyEnd - lineEnd)))
                if (line.find(" call ") != std::string::npos &&
                    line.find(" @sqt.") != std::string::npos)
                    calls.push_back(line);
            return calls;
        }
        at = bodyEnd;
    }
    return calls;
}

// The `load ptr` / `load i64` lines that lie inside an innermost loop of one function of the
// textual LLVM IR. A loop is the text between a block label and a later branch back to it (LLVM
// keeps the layout of a loop contiguous), which is enough for the loops of the generated code.
std::vector<std::string> sqtLoopLoadLines(const std::string &ir, const std::string &function,
                                          bool &found) {
    std::vector<std::string> loads;
    found = false;
    size_t at = ir.find("define ");
    std::string header = "@" + function + "(";
    while (at != std::string::npos) {
        size_t lineEnd = ir.find('\n', at);
        if (ir.substr(at, lineEnd - at).find(header) != std::string::npos)
            break;
        at = ir.find("define ", lineEnd);
    }
    if (at == std::string::npos)
        return loads;
    found = true;
    size_t bodyEnd = ir.find("\n}", at);
    std::vector<std::string> lines = splitLines(ir.substr(at, bodyEnd - at));
    std::map<std::string, size_t> labels;
    for (size_t i = 0; i < lines.size(); ++i)
        if (!lines[i].empty() && lines[i][0] != ' ' && lines[i].find(':') != std::string::npos)
            labels[lines[i].substr(0, lines[i].find(':'))] = i;
    // the loops (label line .. back-edge line); only the innermost ones count: the outer loop of a
    // split loop (K-115) may load a header once per chunk, the element loop inside it may not
    std::vector<std::pair<size_t, size_t>> loops;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (lines[i].find(" br ") == std::string::npos)
            continue;
        for (size_t at2 = lines[i].find("label %"); at2 != std::string::npos;
             at2 = lines[i].find("label %", at2 + 1)) {
            size_t end = lines[i].find_first_of(",", at2);
            auto target = labels.find(lines[i].substr(
                at2 + 7, end == std::string::npos ? std::string::npos : end - at2 - 7));
            if (target != labels.end() && target->second <= i)
                loops.push_back({target->second, i});
        }
    }
    std::set<size_t> inLoop;
    for (const auto &outer : loops) {
        bool innermost = true;
        for (const auto &inner : loops)
            if (inner != outer && inner.first >= outer.first && inner.second <= outer.second)
                innermost = false;
        if (innermost)
            for (size_t k = outer.first; k <= outer.second; ++k)
                inLoop.insert(k);
    }
    for (size_t i : inLoop)
        if (lines[i].find(" = load ptr,") != std::string::npos ||
            lines[i].find(" = load i64,") != std::string::npos)
            loads.push_back(lines[i]);
    return loads;
}

extern "C" int64_t sqtTestProbe(int64_t n) { return n + 1; }

// The primitive `__probe` and the std module `probe` exist only while the tests run
// (tests/std/probe.sqt, compiler/TestPrimitives.h): the production binary has neither.
void registerProbePrimitive() {
    // every tests/std/<name>.sqt is a std module of its own while the tests run
    static std::deque<std::string> sources;
    static std::deque<std::string> names;
    for (const auto &entry : fs::directory_iterator(fs::path(SAQUT_SOURCE_DIR) / "tests" / "std")) {
        if (entry.path().extension() != ".sqt")
            continue;
        std::ifstream input(entry.path(), std::ios::binary);
        std::stringstream buffer;
        buffer << input.rdbuf();
        sources.push_back(buffer.str());
        names.push_back(entry.path().stem().string());
        driver::registerTestStandardSource(names.back().c_str(), sources.back().c_str());
    }
    compiler::registerTestPrimitive({"__probe", "sqt_test_probe"});
    rt::registerSymbol("sqt_test_probe", reinterpret_cast<void *>(&sqtTestProbe));
}

using Check = std::function<void(bool, const std::string &, const std::string &)>;

bool sameOutput(const std::string &out, const Expectations &expected, bool several) {
    std::vector<std::string> got = splitLines(out), wanted = expected.output;
    if (several && expected.anyOrder) {
        std::sort(got.begin(), got.end());
        std::sort(wanted.begin(), wanted.end());
    }
    return got == wanted;
}

// One run of a program and everything expected of what it does.
void checkRun(const fs::path &path, const Expectations &expected,
              const backend::JitOptions &programOptions, const std::string &name, int workers,
              const Check &check) {
    RunResult result = runIsolated(path.string(), programOptions, expected.cycles,
                                   expected.polls >= 0, workers, expected.noLeak);
    if (expected.polls >= 0)
        check(result.err.find("[polls] " + std::to_string(expected.polls) + "\n") !=
                  std::string::npos,
              name + ": exactly " + std::to_string(expected.polls) + " preemption polls",
              "stderr: " + result.err.substr(0, 300));
#if !defined(SAQUT_ASAN_BUILD) && !defined(SAQUT_TSAN_BUILD)
    if (expected.maxRssMb > 0)
        check(result.peakRssMb <= expected.maxRssMb,
              name + ": peak memory at most " + std::to_string(expected.maxRssMb) + " MB",
              "got " + std::to_string(result.peakRssMb) + " MB");
#endif
    for (const std::string &needle : expected.stderrHas)
        check(result.err.find(needle) != std::string::npos, name + ": stderr has `" + needle + "`",
              "stderr: " + result.err.substr(0, 300));
#ifdef SAQUT_TSAN_BUILD
    size_t report = result.err.find("WARNING: ThreadSanitizer");
    check(report == std::string::npos, name + ": no ThreadSanitizer report",
          report == std::string::npos ? "" : result.err.substr(report, 3000));
#endif
    int expectedCode = expected.exitGiven         ? expected.exitCode
                       : !expected.errors.empty() ? 1
                       : !expected.panic.empty()  ? 101
                                                  : 0;
    check(result.code == expectedCode, name + ": exit code",
          "expected " + std::to_string(expectedCode) + ", got " + std::to_string(result.code) +
              "; stderr: " + result.err.substr(0, 300));
    // a panic ends the program, but what it printed before must match too
    if (expected.errors.empty())
        check(sameOutput(result.out, expected, workers > 1), name + ": output",
              "got: " + result.out.substr(0, 300));
    if (!expected.panicLines.empty()) {
        std::vector<std::string> got, wanted = expected.panicLines;
        const std::string directory = path.parent_path().string() + "/";
        for (std::string line : splitLines(result.err)) {
            if (line.find("panic: ") == std::string::npos)
                continue;
            for (size_t at; (at = line.find(directory)) != std::string::npos;)
                line.erase(at, directory.size()); // files are named without the test directory
            got.push_back(line);
        }
        std::sort(got.begin(), got.end());
        std::sort(wanted.begin(), wanted.end());
        check(got == wanted, name + ": exactly the expected panic lines",
              std::to_string(got.size()) + " lines; stderr: " + result.err.substr(0, 600));
    }
    for (const std::string &error : expected.errors)
        check(result.err.find(error) != std::string::npos, name + ": diagnostic `" + error + "`",
              "stderr: " + result.err.substr(0, 400));
    if (!expected.panic.empty())
        check(result.err.find(expected.panic) != std::string::npos, name + ": panic message",
              "stderr: " + result.err.substr(0, 300));
    if (!expected.panicAt.empty())
        check(result.err.find(expected.panicAt) != std::string::npos, name + ": panic position",
              "stderr: " + result.err.substr(0, 300));
    if (!expected.errors.empty()) {
        size_t reported = 0;
        for (size_t at = result.err.find(": error: "); at != std::string::npos;
             at = result.err.find(": error: ", at + 1))
            ++reported;
        check(reported == expected.errors.size(), name + ": exactly the expected diagnostics",
              std::to_string(reported) + " errors reported, " +
                  std::to_string(expected.errors.size()) +
                  " expected; stderr: " + result.err.substr(0, 600));
    }
    if (!expected.errors.empty())
        check(result.out.empty(), name + ": a program with compile errors prints nothing",
              "stdout: " + result.out.substr(0, 200));
}

} // namespace

int sqtTests(const backend::JitOptions &options) {
    int failures = 0, checks = 0, programs = 0;
    registerProbePrimitive();
    const Check check = [&](bool ok, const std::string &what, const std::string &detail) {
        ++checks;
        if (!ok) {
            ++failures;
            std::printf("  [FAIL] sqt: %s\n         %s\n", what.c_str(), detail.c_str());
        }
    };
    fs::path directory = fs::path(SAQUT_SOURCE_DIR) / "tests" / "sqt";
    std::vector<fs::path> files;
    if (fs::exists(directory))
        for (auto &entry : fs::directory_iterator(directory))
            if (entry.path().extension() == ".sqt")
                files.push_back(entry.path());
    std::sort(files.begin(), files.end());
    for (const fs::path &path : files) {
        std::string name = path.filename().string(), text;
        {
            std::ifstream input(path, std::ios::binary);
            std::stringstream buffer;
            buffer << input.rdbuf();
            text = buffer.str();
        }
        Expectations expected = readExpectations(text);
        rt::setPreemptDisabled(expected.preemptOff); // before any compilation of this program
        ++programs;
        backend::JitOptions programOptions = options;
        if (expected.debug)
            programOptions.debugger = true;
        // a program that starts threads runs a second time with several workers
        bool threaded = expected.errors.empty() && (text.find("spawn ") != std::string::npos ||
                                                    text.find("onMessage(") != std::string::npos);
        if (!expected.parallel)
            checkRun(path, expected, programOptions, name, 1, check);
        if (threaded)
            checkRun(path, expected, programOptions, name + " [4 workers]", 4, check);
        if (!expected.panicLines.empty() && !programOptions.debugger) {
            backend::JitOptions debugging = programOptions;
            debugging.debugger = true;
            checkRun(path, expected, debugging, name + " [debug]", 1, check);
            checkRun(path, expected, debugging, name + " [debug, 4 workers]", 4, check);
        }
        if (!expected.noRuntimeCall.empty() || !expected.runtimeCall.empty()) {
            backend::JitOptions dumping = options;
            dumping.dumpLLVM = true;
            RunResult dumped = runIsolated(path.string(), dumping);
            auto called = [&](const std::string &symbol) {
                for (const std::string &line : splitLines(dumped.err))
                    if (line.find("call ") != std::string::npos &&
                        line.find("@" + symbol + "(") != std::string::npos)
                        return true;
                return false;
            };
            for (const std::string &symbol : expected.noRuntimeCall)
                check(!called(symbol), name + ": the optimized code never calls " + symbol, "");
            for (const std::string &symbol : expected.runtimeCall)
                check(called(symbol), name + ": the optimized code calls " + symbol, "");
        }
        if (!expected.mayCycle.empty()) {
            backend::JitOptions dumping = options;
            dumping.dumpCycles = true;
            RunResult dumped = runIsolated(path.string(), dumping);
            for (const std::string &entry : expected.mayCycle) { // "Name yes"
                size_t space = entry.rfind(' ');
                std::string line =
                    "may_cycle " + entry.substr(0, space) + ": " + entry.substr(space + 1);
                bool found = false;
                for (const std::string &actual : splitLines(dumped.err))
                    found = found || actual == line;
                check(found, name + ": " + line, "stderr: " + dumped.err.substr(0, 400));
            }
        }
        if (!expected.noCalls.empty() || !expected.noLoopLoads.empty() ||
            !expected.noFunctions.empty()) {
            backend::JitOptions dumping = options;
            dumping.dumpLLVM = true;
            RunResult dumped = runIsolated(path.string(), dumping);
            for (const std::string &text : expected.noFunctions) {
                std::string defined;
                for (const std::string &line : splitLines(dumped.err))
                    if (line.compare(0, 7, "define ") == 0 && line.find(text) != std::string::npos)
                        defined += line.substr(0, 120) + " | ";
                check(defined.empty(), name + ": no function `" + text + "` is compiled", defined);
            }
            for (const std::string &function : expected.noLoopLoads) {
                bool found = false;
                std::vector<std::string> loads = sqtLoopLoadLines(dumped.err, function, found);
                std::string detail = found ? "" : "no such function in the optimized LLVM IR";
                for (const std::string &line : loads)
                    detail += line.substr(0, 160) + " | ";
                check(found && loads.empty(),
                      name + ": @" + function + " loads no array header in a loop", detail);
            }
            for (const std::string &function : expected.noCalls) {
                bool found = false;
                std::vector<std::string> calls = sqtCallLines(dumped.err, function, found);
                std::string detail = found ? "" : "no such function in the optimized LLVM IR";
                for (const std::string &line : calls)
                    detail += line.substr(0, 160) + " | ";
                check(found && calls.empty(), name + ": @" + function + " calls no sqt.* function",
                      detail);
            }
        }
    }
    std::printf("sqt tests: %d checks, %d programs, %d failed\n", checks, programs, failures);
    return failures;
}

} // namespace saqut::driver
