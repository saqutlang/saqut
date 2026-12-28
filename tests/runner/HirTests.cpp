// tests/hir/*.hir (round trips, lowering, output / panic / leak, rc-opt and debug tag
// equivalence) and tests/neg-hir/*.hir (verifier errors).
#include "driver/HirDriver.h"

#include "driver/Execute.h"
#include "driver/HirSource.h"
#include "runner/Tests.h"
#include "runner/HirTests.h"
#include "heavyir/Parser.h"
#include "lightir/Parser.h"

#include <algorithm>
#include <cstdio>
#include <sstream>

namespace saqut::driver {

namespace {

namespace fs = std::filesystem;

struct Directives {
    std::vector<std::string> out;    // ; OUTPUT: line
    std::string panic;               // ; PANIC: substring (exit 101 expected)
    std::vector<std::string> nocall; // ; NO_CALLS: @function  (no call other than rt_panic in
                                     // the lowered LightIR)
    std::string error;               // ; ERROR: substring (negative test)
    bool leakExpected = false;       // ; LEAK_EXPECTED (the detector's own test: exit 3)
    unsigned stackKB = 0;            // ; STACK_KB: N  (@main runs on a thread with an N KB stack)
    bool debug = false;              // ; DEBUG: on  (run as with --debug: overflow checks, K-80)
    std::vector<std::string> unknown; // comment lines that look like a directive but are none
};

Directives readDirectives(const std::string &text) {
    Directives directives;
    for (const std::string &line : splitLines(text)) {
        std::string value;
        if (takeDirective(line, "; OUTPUT: ", value))
            directives.out.push_back(value);
        else if (line == "; OUTPUT:")
            directives.out.push_back("");
        else if (takeDirective(line, "; PANIC: ", value))
            directives.panic = value;
        else if (takeDirective(line, "; NO_CALLS: @", value))
            directives.nocall.push_back(value);
        else if (takeDirective(line, "; ERROR: ", value))
            directives.error = value;
        else if (line == "; LEAK_EXPECTED")
            directives.leakExpected = true;
        else if (takeDirective(line, "; STACK_KB: ", value))
            directives.stackKB = static_cast<unsigned>(std::stoul(value));
        else if (line == "; DEBUG: on")
            directives.debug = true;
        else if (looksLikeDirective(line, ";",
                                    {"OUTPUT", "PANIC", "NO_CALLS", "ERROR", "LEAK_EXPECTED",
                                     "STACK_KB", "DEBUG"}))
            directives.unknown.push_back(line);
    }
    return directives;
}

void checkUnknown(const std::string &name, const Directives &directives, TestReport &report) {
    for (const std::string &line : directives.unknown)
        report.check(false, name + ": unknown directive", line);
}

struct Totals {
    int runs = 0, negatives = 0;
    long long descriptorObjects = 0;
    unsigned rcPairs = 0;
};

// One program of tests/hir.
struct Program {
    fs::path path;
    std::string name;
    Directives directives;
    std::unique_ptr<hir::Module> module;
    std::string printed; // hir::print of the module
    std::unique_ptr<lir::Module> lowered;
    backend::JitOptions runOptions;
    ProcessResult result; // the run without rc-opt
};

ProcessResult runProgram(const hir::Module &module, const Program &program) {
    return runInChild([&] {
        ExecuteOptions execute;
        execute.stackKB = program.directives.stackKB;
        execute.runtimeChecks = true; // desc checking is always on in tests
        execute.reportDescriptors = true;
        return executeModule(module, program.runOptions, execute);
    });
}

std::unique_ptr<hir::Module> parseAgain(const std::string &text, const std::string &name,
                                        std::string &error) {
    hir::ParseOptions options;
    options.moduleName = name;
    return hir::parse(text, options, error);
}

// print -> parse -> print of the LightIR
bool lightIrRoundTrips(const lir::Module &module, const std::string &name, std::string &error) {
    std::string printed = lir::print(module);
    lir::ParseOptions options;
    options.moduleName = name;
    auto again = lir::parse(printed, options, error);
    return again && lir::print(*again) == printed;
}

void checkLoweredRoundTrips(const Program &program, TestReport &report) {
    std::string debugError;
    auto debugged = lowerChecked(*program.module, debugError, true);
    // lowering with debug on: the LightIR must verify and round-trip together with its debug model
    std::string parseError;
    bool same = debugged && lightIrRoundTrips(*debugged, program.module->name, parseError);
    report.check(same, program.name + " LightIR with debug (verification + round trip)",
                 !debugError.empty()  ? debugError
                 : parseError.empty() ? "text differs"
                                      : parseError);
    std::string error;
    bool plain = lightIrRoundTrips(*program.lowered, program.lowered->name, error);
    report.check(plain, program.name + " lowered LightIR round trip",
                 error.empty() ? "text differs" : error);
}

void checkNoCalls(const Program &program, TestReport &report) {
    for (auto &function : program.directives.nocall) {
        auto *lowered = program.lowered->getFunction(function);
        int calls = 0;
        std::string which;
        if (lowered)
            for (auto &block : lowered->blocks)
                for (auto &instruction : block->insts)
                    if ((instruction->op == lir::Opcode::Call &&
                         instruction->callee->name != "rt_panic") ||
                        instruction->op == lir::Opcode::CallIndirect) {
                        ++calls;
                        which += " @" + (instruction->callee ? instruction->callee->name
                                                             : std::string("?"));
                    }
        report.check(lowered && calls == 0,
                     program.name + ": @" + function + " has no calls in the lowered LightIR",
                     lowered ? std::to_string(calls) + " calls found:" + which
                             : "no such function");
    }
}

// rc-opt equivalence: when the same program runs with rc-opt on (-O3) and off, the output, exit
// code (3 = leak) and (on panic) stderr must be identical. `program.result` is without rc-opt.
void checkRcOptEquivalence(const Program &program, const backend::JitOptions &options,
                           TestReport &report, Totals &totals) {
    std::string error;
    auto optimized = loadHir(program.path.string(), error);
    auto stats = optimized ? applyRcOpt(*optimized, options) : hir::RcOptStats{};
    auto errors = optimized ? hir::verify(*optimized) : std::vector<std::string>{};
    report.check(optimized && errors.empty(), program.name + " HeavyIR verification after rc-opt",
                 errors.empty() ? error : errors[0]);
    if (!optimized)
        return;
    const ProcessResult &plain = program.result;
    ProcessResult result = runProgram(*optimized, program);
    bool panics = !program.directives.panic.empty();
    bool same = result.code == plain.code && result.out == plain.out &&
                (!panics || result.err == plain.err);
    report.check(same,
                 program.name + " rc-opt on/off equivalent (" + std::to_string(stats.pairs()) +
                     " pairs removed)",
                 "exit " + std::to_string(plain.code) + " -> " + std::to_string(result.code) +
                     (result.out != plain.out ? ", stdout differs" : "") +
                     (result.err != plain.err && panics ? ", stderr differs" : ""));
    totals.rcPairs += stats.pairs();
}

// CRITICAL: behavior must stay identical when all debug tags are removed
void checkStrippedTags(const Program &program, TestReport &report) {
    std::string error;
    auto stripped = parseAgain(program.printed, program.module->name, error);
    if (!stripped) {
        report.check(false, program.name + " copy without tags", error);
        return;
    }
    bool hadTags = program.printed.find("\ndebug ") != std::string::npos;
    hir::stripDebug(*stripped);
    std::string printed = hir::print(*stripped);
    std::string lowerError;
    auto lowered = lowerChecked(*stripped, lowerError);
    report.check(printed.find("\ndebug ") == std::string::npos &&
                     (!hadTags || printed != program.printed),
                 program.name + " tags removed", "the printer still writes tags");
    report.check(lowered && lir::print(*lowered) == lir::print(*program.lowered),
                 program.name + " without tags: lowered LightIR is the same",
                 lowerError.empty() ? "LightIR text differs" : lowerError);
    ProcessResult result = runProgram(*stripped, program);
    report.check(result.code == program.result.code && result.out == program.result.out,
                 program.name + " without tags: output and exit code are the same",
                 "exit " + std::to_string(program.result.code) + " -> " +
                     std::to_string(result.code));
}

// A run that ends normally: no leak, validated descriptors and the expected output.
void checkCleanRun(const Program &program, TestReport &report, Totals &totals) {
    const ProcessResult &result = program.result;
    std::vector<std::string> got = splitLines(result.out);
    const std::vector<std::string> &wanted = program.directives.out;
    report.check(result.code == 0, program.name + " (exit 0, no leak, desc validated)",
                 "exit " + std::to_string(result.code) + ", stderr: " + result.err);
    long long created = -1, validated = -2;
    if (auto at = result.err.find("saqut-desc: "); at != std::string::npos)
        std::sscanf(result.err.c_str() + at, "saqut-desc: created=%lld validated=%lld", &created,
                    &validated);
    report.check(created == validated, program.name + " desc check", result.err);
    if (created > 0)
        totals.descriptorObjects += created;
    std::string difference;
    for (size_t k = 0; k < std::max(got.size(), wanted.size()); ++k) {
        std::string found = k < got.size() ? got[k] : "<yok>";
        std::string expected = k < wanted.size() ? wanted[k] : "<yok>";
        if (found != expected) {
            difference = "line " + std::to_string(k + 1) + ": expected '" + expected + "', got '" +
                         found + "'";
            break;
        }
    }
    report.check(difference.empty(), program.name + " output", difference);
}

void checkExpectedEnd(const Program &program, TestReport &report, Totals &totals) {
    const ProcessResult &result = program.result;
    std::string detail = "exit " + std::to_string(result.code) + ", stderr: " + result.err;
    if (program.directives.leakExpected) {
        report.check(result.code == 3 &&
                         result.err.find("LEAK: 1 live allocations when @main finished") !=
                             std::string::npos,
                     program.name + " (the leak must be caught)", detail);
    } else if (!program.directives.panic.empty()) {
        report.check(result.code == 101 &&
                         result.err.find(program.directives.panic) != std::string::npos,
                     program.name + " (a panic is expected)", detail);
    } else {
        checkCleanRun(program, report, totals);
    }
}

void testProgram(const fs::path &path, const backend::JitOptions &options, TestReport &report,
                 Totals &totals) {
    Program program;
    program.path = path;
    program.name = path.filename().string();
    std::string text, error;
    readFile(path.string(), text);
    program.directives = readDirectives(text);
    checkUnknown(program.name, program.directives, report);
    program.module = loadHir(path.string(), error);
    if (!program.module) {
        report.check(false, program.name, error);
        return;
    }
    // round trip: print -> parse -> print
    program.printed = hir::print(*program.module);
    std::string parseError;
    auto again = parseAgain(program.printed, program.module->name, parseError);
    report.check(again && hir::print(*again) == program.printed, program.name + " round trip",
                 parseError.empty() ? "text differs" : parseError);
    // lowering and NO_CALLS (field_get/array access must not produce calls)
    program.lowered = lowerChecked(*program.module, error);
    if (!program.lowered) {
        report.check(false, program.name + " lowering", error);
        return;
    }
    checkLoweredRoundTrips(program, report);
    checkNoCalls(program, report);
    ++totals.runs;
    program.runOptions = options;
    program.runOptions.debugger = options.debugger || program.directives.debug;
    program.result = runProgram(*program.module, program);
    checkRcOptEquivalence(program, options, report, totals);
    checkStrippedTags(program, report);
    checkExpectedEnd(program, report, totals);
}

void testNegative(const fs::path &path, TestReport &report) {
    std::string name = path.filename().string(), text, error;
    readFile(path.string(), text);
    Directives directives = readDirectives(text);
    checkUnknown(name, directives, report);
    auto module = loadHir(path.string(), error);
    report.check(!module && !directives.error.empty() &&
                     error.find(directives.error) != std::string::npos,
                 "negative: " + name,
                 "expected: '" + directives.error + "'  got: '" +
                     (module ? std::string("(no error)") : error) + "'");
}

// The .hir files of tests/<name> that are asked for.
std::vector<fs::path> chosenFiles(const char *name, const char *only, const char *directory) {
    std::vector<fs::path> files;
    if (directory != nullptr && std::string(directory) != name)
        return files;
    for (auto &path : listFiles(fs::path(SAQUT_SOURCE_DIR) / "tests" / name, ".hir"))
        if (only == nullptr || path.filename().string().find(only) != std::string::npos)
            files.push_back(path);
    return files;
}

} // namespace

int hirTests(const backend::JitOptions &options, const char *only, const char *directory) {
    TestReport report;
    Totals totals;
    fs::path root(SAQUT_SOURCE_DIR);
    std::vector<fs::path> programs = chosenFiles("hir", only, directory),
                          rcOpts = chosenFiles("rcopt", only, directory),
                          negatives = chosenFiles("neg-hir", only, directory);
    const char *suite = directory != nullptr ? directory : "hir";
    if (only != nullptr && programs.empty() && rcOpts.empty() && negatives.empty()) {
        std::printf("%s tests: no program matches '%s'\n", suite, only);
        return -1;
    }
    for (auto &path : programs)
        testProgram(path, options, report, totals);
    if (only == nullptr && directory == nullptr) // built in: no file name to choose them by
        runRuntimeContractTests(options, root, report);
    runRcOptTests(options, rcOpts, report);
    for (auto &path : negatives) {
        ++totals.negatives;
        testNegative(path, report);
    }
    std::printf("%s tests: %d/%d passed (%d programs run, %d negative; %lld heap objects had "
                "their desc header validated at birth+death; "
                "rc-opt equivalence removed %u pairs)\n",
                suite, report.checks - report.failures, report.checks, totals.runs, totals.negatives,
                totals.descriptorObjects, totals.rcPairs);
    return report.failures;
}

} // namespace saqut::driver
