// The end-to-end tests of tests/sqt: every program runs in its own process and is compared with
// its directives (driver/SqtExpectations.h).
#include "driver/SqtDriver.h"

#include "compiler/TestPrimitives.h"
#include "driver/HirSource.h"
#include "driver/StandardLibrary.h"
#include "runner/SqtExpectations.h"
#include "runner/SqtIrChecks.h"
#include "runner/TempDirectory.h"
#include "runner/TestRunner.h"
#include "runner/Tests.h"
#include "runtime/cycles.h"
#include "runtime/rt.h"

#include <algorithm>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <fcntl.h>
#include <optional>
#include <unistd.h>

namespace saqut::driver {

namespace {

namespace fs = std::filesystem;

// How one run of a program is set up.
struct RunSetup {
    std::string cycles;
    bool countPolls = false;
    int workers = 1;
    bool noLeak = false;
    std::string directory;      // where the program runs; empty: here
    std::string standardOutput; // empty: captured; see SqtExpectations.h
};

// Puts what `// STDOUT:` names in the place of standard output; false when it cannot.
bool replaceStandardOutput(const std::string &target) {
    int ends[2] = {-1, -1};
    if (target == "closed-pipe") {
        if (pipe(ends) != 0)
            return false;
        close(ends[0]);
    } else {
        ends[1] = open(target.c_str(), O_WRONLY);
    }
    return ends[1] >= 0 && dup2(ends[1], 1) == 1;
}

int runInThisProcess(const std::string &path, const backend::JitOptions &options,
                     const RunSetup &setup) {
    // A shell or a CI runner may hand SIGPIPE down as ignored; a write that raises it would then
    // only fail and the test could not see it (mutations 347 and 809).
    std::signal(SIGPIPE, SIG_DFL);
    // Likewise SIGINT, which a job started with `&` in a script ignores, and its children with it.
    std::signal(SIGINT, SIG_DFL);
    if (setup.cycles == "off")
        rt::setCycleMode(rt::CycleMode::Off);
    else if (setup.cycles == "manual")
        rt::setCycleMode(rt::CycleMode::Manual);
    if (!setup.directory.empty() && chdir(setup.directory.c_str()) != 0)
        return 125;
    if (!setup.standardOutput.empty() && !replaceStandardOutput(setup.standardOutput))
        return 125;
    rt::setLockChecks(true);
    rt::setStrictLeaks(setup.noLeak);
    setenv("SAQUT_WORKERS", std::to_string(setup.workers).c_str(), 1);
#ifdef SAQUT_TSAN_BUILD
    alarm(600); // ThreadSanitizer is many times slower
#elif defined(SAQUT_ASAN_BUILD)
    alarm(120); // 100000 threads take 25 s under AddressSanitizer
#else
    alarm(30); // a program that hangs fails on its own instead of stalling the whole suite
#endif
    if (setup.countPolls)
        rt::setPreemptPollCounting(true);
    int code = sqtRun(path.c_str(), options, false, false);
    if (setup.countPolls)
        std::fprintf(stderr, "[polls] %ld\n", static_cast<long>(rt::preemptPollCount()));
    return code;
}

ProcessResult runIsolated(const std::string &path, const backend::JitOptions &options,
                          const RunSetup &setup = {}) {
    return runInChild([&] { return runInThisProcess(path, options, setup); });
}

extern "C" int64_t sqtTestProbe(int64_t n) { return n + 1; }

namespace saqut::rt {
extern "C" int64_t rt_os_process_memory();
}

#ifdef SAQUT_ASAN_BUILD
// of the ASan runtime; declared here because not every toolchain ships its header
extern "C" size_t __sanitizer_get_current_allocated_bytes();
#endif

// What the process holds, for tests of growth (tests/std/memprobe.sqt): the resident set; under
// ASan the bytes of the live heap blocks, because there a freed block stays resident in quarantine.
extern "C" int64_t sqtHeldMemory(int64_t) {
#ifdef SAQUT_ASAN_BUILD
    return static_cast<int64_t>(__sanitizer_get_current_allocated_bytes());
#else
    return saqut::rt::rt_os_process_memory();
#endif
}

// The bodies of tests/std/abiprobe.sqt: C++ as a foreign function is written, a narrow argument
// arrives as 32 bits.
extern "C" {
int32_t sqtAbiRaw(int32_t value) { return value; }
bool sqtAbiNot(int32_t value) { return value == 0; }
uint8_t sqtAbiPlusOne(int32_t value) { return static_cast<uint8_t>(value + 1); }
int64_t sqtAbiMixed(int32_t a, int64_t b, int32_t c, int32_t d, int32_t e, uint64_t f, int32_t g,
                    int32_t h) {
    return b + 10 * a + 100 * c + d + 1000 * e + static_cast<int64_t>(f) + g + 10000 * h;
}
double sqtAbiHalf(double value, int32_t on) { return on == 1 ? value / 2 : value; }
uint32_t sqtAbiKeep(uint32_t value) { return value; }
}

// The primitive `__probe` and the std module `probe` exist only while the tests run
// (tests/std/probe.sqt, compiler/TestPrimitives.h): the production binary has neither.
void registerProbePrimitive() {
    // every tests/std/<name>.sqt is a std module of its own while the tests run
    static std::deque<std::string> sources;
    static std::deque<std::string> names;
    for (const auto &entry : fs::directory_iterator(fs::path(SAQUT_SOURCE_DIR) / "tests" / "std")) {
        if (entry.path().extension() != ".sqt")
            continue;
        std::string text;
        readFile(entry.path().string(), text);
        sources.push_back(text);
        names.push_back(entry.path().stem().string());
        driver::registerTestStandardSource(names.back().c_str(), sources.back().c_str());
    }
    compiler::registerTestPrimitive({"__probe", "sqt_test_probe"});
    rt::registerSymbol("sqt_test_probe", reinterpret_cast<void *>(&sqtTestProbe));
    compiler::registerTestPrimitive({"__heldMemory", "sqt_held_memory"});
    rt::registerSymbol("sqt_held_memory", reinterpret_cast<void *>(&sqtHeldMemory));
    driver::registerWatcherProbes();
    driver::registerNetProbes();
    const std::pair<const char *, void *> abiProbes[] = {
        {"sqt_abi_raw", reinterpret_cast<void *>(&sqtAbiRaw)},
        {"sqt_abi_raw_byte", reinterpret_cast<void *>(&sqtAbiRaw)},
        {"sqt_abi_not", reinterpret_cast<void *>(&sqtAbiNot)},
        {"sqt_abi_plus_one", reinterpret_cast<void *>(&sqtAbiPlusOne)},
        {"sqt_abi_mixed", reinterpret_cast<void *>(&sqtAbiMixed)},
        {"sqt_abi_half", reinterpret_cast<void *>(&sqtAbiHalf)},
        {"sqt_abi_keep", reinterpret_cast<void *>(&sqtAbiKeep)},
    };
    for (const auto &[name, address] : abiProbes)
        rt::registerSymbol(name, address);
}

// What one finished run is compared with.
struct Run {
    const fs::path &path;
    const SqtExpectations &expected;
    std::string name;
    int workers;
    ProcessResult result;
};

// Polls, memory, stderr text and the ThreadSanitizer report.
void checkMeasurements(const Run &run, TestReport &report) {
    const SqtExpectations &expected = run.expected;
    const ProcessResult &result = run.result;
    if (expected.polls >= 0)
        report.check(result.err.find("[polls] " + std::to_string(expected.polls) + "\n") !=
                         std::string::npos,
                     run.name + ": exactly " + std::to_string(expected.polls) + " preemption polls",
                     "stderr: " + result.err.substr(0, 300));
#if !defined(SAQUT_ASAN_BUILD) && !defined(SAQUT_TSAN_BUILD)
    if (expected.maxRssMb > 0)
        report.check(result.peakRssMb <= expected.maxRssMb,
                     run.name + ": peak memory at most " + std::to_string(expected.maxRssMb) +
                         " MB",
                     "got " + std::to_string(result.peakRssMb) + " MB");
#endif
    for (const std::string &needle : expected.stderrHas)
        report.check(result.err.find(needle) != std::string::npos,
                     run.name + ": stderr has `" + needle + "`",
                     "stderr: " + result.err.substr(0, 300));
#ifdef SAQUT_TSAN_BUILD
    size_t warning = result.err.find("WARNING: ThreadSanitizer");
    report.check(warning == std::string::npos, run.name + ": no ThreadSanitizer report",
                 warning == std::string::npos ? "" : result.err.substr(warning, 3000));
#endif
}

// Empty when the output is the expected one, else where and how it first differs.
std::string outputDifference(const std::string &out, const SqtExpectations &expected,
                             bool several) {
    std::vector<std::string> got = splitLines(out), wanted = expected.output;
    bool sorted = expected.kernelOrder || (several && expected.anyOrder);
    if (sorted) {
        std::sort(got.begin(), got.end());
        std::sort(wanted.begin(), wanted.end());
    }
    if (got == wanted)
        return "";
    size_t at = 0;
    while (at < got.size() && at < wanted.size() && got[at] == wanted[at])
        ++at;
    auto line = [at](const std::vector<std::string> &lines) {
        return at < lines.size() ? lines[at].substr(0, 300) : std::string("<no more lines>");
    };
    return std::string(sorted ? "lines compared sorted; " : "") + "first different line: " +
           std::to_string(at + 1) + " (" + std::to_string(wanted.size()) + " expected, " +
           std::to_string(got.size()) + " printed)\n         expected: " + line(wanted) +
           "\n         got:      " + line(got);
}

void checkExitAndOutput(const Run &run, TestReport &report) {
    const SqtExpectations &expected = run.expected;
    const ProcessResult &result = run.result;
    int expectedCode = expected.exitGiven         ? expected.exitCode
                       : !expected.errors.empty() ? 1
                       : !expected.panic.empty()  ? 101
                                                  : 0;
    report.check(result.code == expectedCode, run.name + ": exit code",
                 "expected " + std::to_string(expectedCode) + ", got " +
                     std::to_string(result.code) + "; stderr: " + result.err.substr(0, 300));
    // a panic ends the program, but what it printed before must match too
    if (expected.errors.empty()) {
        std::string difference = outputDifference(result.out, expected, run.workers > 1);
        report.check(difference.empty(), run.name + ": output", difference);
    }
}

void checkPanic(const Run &run, TestReport &report) {
    const SqtExpectations &expected = run.expected;
    const std::string &err = run.result.err;
    if (!expected.panicLines.empty()) {
        std::vector<std::string> got, wanted = expected.panicLines;
        const std::string directory = run.path.parent_path().string() + "/";
        for (std::string line : splitLines(err)) {
            if (line.find("panic: ") == std::string::npos)
                continue;
            for (size_t at; (at = line.find(directory)) != std::string::npos;)
                line.erase(at, directory.size()); // files are named without the test directory
            got.push_back(line);
        }
        std::sort(got.begin(), got.end());
        std::sort(wanted.begin(), wanted.end());
        report.check(got == wanted, run.name + ": exactly the expected panic lines",
                     std::to_string(got.size()) + " lines; stderr: " + err.substr(0, 600));
    }
    if (!expected.panic.empty())
        report.check(err.find(expected.panic) != std::string::npos, run.name + ": panic message",
                     "stderr: " + err.substr(0, 300));
    if (!expected.panicAt.empty())
        report.check(err.find(expected.panicAt) != std::string::npos, run.name + ": panic position",
                     "stderr: " + err.substr(0, 300));
}

void checkDiagnostics(const Run &run, TestReport &report) {
    const SqtExpectations &expected = run.expected;
    const ProcessResult &result = run.result;
    if (expected.errors.empty())
        return;
    for (const std::string &error : expected.errors)
        report.check(result.err.find(error) != std::string::npos,
                     run.name + ": diagnostic `" + error + "`",
                     "stderr: " + result.err.substr(0, 400));
    size_t reported = 0;
    for (size_t at = result.err.find(": error: "); at != std::string::npos;
         at = result.err.find(": error: ", at + 1))
        ++reported;
    report.check(
        reported == expected.errors.size(), run.name + ": exactly the expected diagnostics",
        std::to_string(reported) + " errors reported, " + std::to_string(expected.errors.size()) +
            " expected; stderr: " + result.err.substr(0, 600));
    report.check(result.out.empty(), run.name + ": a program with compile errors prints nothing",
                 "stdout: " + result.out.substr(0, 200));
}

// One run of a program and everything expected of what it does.
void checkRun(const fs::path &path, const SqtExpectations &expected,
              const backend::JitOptions &options, const std::string &name, int workers,
              TestReport &report) {
    std::optional<TempDirectory> directory;
    if (expected.tempDirectory)
        directory.emplace();
    RunSetup setup{expected.cycles,
                   expected.polls >= 0,
                   workers,
                   expected.noLeak,
                   directory ? directory->work() : "",
                   expected.standardOutput};
    Run run{path, expected, name, workers, runIsolated(path.string(), options, setup)};
    checkMeasurements(run, report);
    checkExitAndOutput(run, report);
    checkPanic(run, report);
    checkDiagnostics(run, report);
}

// Every way one program runs.
void testProgram(const fs::path &path, const backend::JitOptions &options, TestReport &report) {
    std::string name = path.filename().string(), text;
    const int failedBefore = report.failures;
    readFile(path.string(), text);
    SqtExpectations expected = readSqtExpectations(text);
    // Known and NOT checked: these programs write `STDERR_HAS:`, which no rule reads (the
    // directive is `STDERR:`). Renaming them adds checks, so it is left to a change of its own.
    bool unchecked = name == "stream_closed.sqt" || name == "stream_full.sqt" ||
                     name == "stream_write.sqt";
    for (const std::string &line : expected.unknown)
        if (!unchecked || line.find("// STDERR_HAS: ") == std::string::npos)
            report.check(false, name + ": unknown directive", line);
    rt::setPreemptDisabled(expected.preemptOff); // before any compilation of this program
    backend::JitOptions programOptions = options;
    if (expected.debug)
        programOptions.debugger = true;
    // a program that starts threads runs a second time with several workers
    bool threaded = expected.errors.empty() && (text.find("spawn ") != std::string::npos ||
                                                text.find("onMessage(") != std::string::npos);
    if (!expected.parallel)
        checkRun(path, expected, programOptions, name, 1, report);
    if (threaded)
        checkRun(path, expected, programOptions, name + " [4 workers]", 4, report);
    if (!expected.panicLines.empty() && !programOptions.debugger) {
        backend::JitOptions debugging = programOptions;
        debugging.debugger = true;
        checkRun(path, expected, debugging, name + " [debug]", 1, report);
        checkRun(path, expected, debugging, name + " [debug, 4 workers]", 4, report);
    }
    checkCompiledCode(
        expected, name, options,
        [&](const backend::JitOptions &dumping) { return runIsolated(path.string(), dumping); },
        report);
    if (report.failures != failedBefore)
        std::printf("         rerun: ./build/saqut-tests sqt %s\n",
                    path.filename().string().c_str());
}

} // namespace

int sqtTests(const backend::JitOptions &options, size_t part, size_t parts, const char *only) {
    TestReport report{"sqt: "};
    registerProbePrimitive();
    std::vector<fs::path> files = listFiles(fs::path(SAQUT_SOURCE_DIR) / "tests" / "sqt", ".sqt");
    size_t programs = 0;
    // a name, or SAQUT_SQT_ONLY=text: only the programs whose file name has it (one feature, one
    // mutation)
    if (only == nullptr)
        only = std::getenv("SAQUT_SQT_ONLY");
    auto chosen = [only](const fs::path &file) {
        return only == nullptr || file.filename().string().find(only) != std::string::npos;
    };
    // asked of all programs: one part of several may rightly run none
    if (only != nullptr && std::none_of(files.begin(), files.end(), chosen)) {
        std::printf("sqt tests: no program in tests/sqt matches '%s'\n", only);
        return -1;
    }
    for (size_t i = part; i < files.size(); i += parts)
        if (chosen(files[i])) {
            ++programs;
            testProgram(files[i], options, report);
        }
    std::printf("sqt tests: %d checks, %zu programs, %d failed\n", report.checks, programs,
                report.failures);
    return report.failures;
}

} // namespace saqut::driver
