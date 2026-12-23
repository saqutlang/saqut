// Argument parsing (driver/CommandLine.h).
#include "driver/CommandLine.h"

#include "driver/Usage.h"
#include "runtime/Experiment.h"
#include "runtime/cycles.h"
#include "runtime/heap.h"
#include "support/CompilerMutation.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace saqut::driver {

namespace {

bool is(const char *argument, const char *flag) { return !std::strcmp(argument, flag); }

// Flags that only set a field.
bool parseSwitch(const char *argument, CommandLine &line) {
    backend::JitOptions &options = line.options;
    if (is(argument, "--no-rc-opt"))
        options.rcOpt = false;
    else if (is(argument, "-g") || is(argument, "--debug"))
        options.debugger = true;
    else if (is(argument, "--dump-lir"))
        line.dumpLIR = true;
    else if (is(argument, "--dump-hir"))
        line.dumpHir = true;
    else if (is(argument, "--dump-hir-opt"))
        options.dumpHirOptimized = true;
    else if (is(argument, "--dump-llvm"))
        options.dumpLLVM = true;
    else if (is(argument, "--dump-cycles"))
        options.dumpCycles = true;
    else if (is(argument, "--time"))
        line.timing = true;
    else if (argument[0] == '-' && argument[1] == 'O' && argument[2] >= '0' && argument[2] <= '3')
        options.optLevel = argument[2] - '0';
    else
        return false;
    return true;
}

// --preempt=, --cycles= and the hidden --alloc=malloc. A value ends the call.
std::optional<int> parseRuntimeFlag(const char *argument, bool &known) {
    known = true;
    if (!std::strncmp(argument, "--preempt=", 10)) {
        if (is(argument + 10, "off"))
            rt::setPreemptDisabled(true);
        else if (!is(argument + 10, "on")) {
            std::fprintf(stderr, "saqut: --preempt expects on or off\n");
            return 2;
        }
    } else if (!std::strncmp(argument, "--cycles=", 9)) {
        const char *mode = argument + 9;
        if (is(mode, "auto"))
            rt::setCycleMode(rt::CycleMode::Auto);
        else if (is(mode, "manual"))
            rt::setCycleMode(rt::CycleMode::Manual);
        else if (is(mode, "off"))
            rt::setCycleMode(rt::CycleMode::Off);
        else if (is(mode, "none-exp"))
            rt::setCyclesDisabled(true); // hidden: measurement only
        else {
            std::fprintf(stderr, "saqut: --cycles expects auto, manual or off\n");
            return 2;
        }
    } else if (is(argument, "--alloc=malloc")) {
        rt::heapSetMallocMode(true); // hidden: one malloc per block
    } else {
        known = false;
    }
    return std::nullopt;
}

#ifdef SAQUT_EXPERIMENT
// The hidden switches of the T-0 experiment.
std::optional<int> parseExperimentFlag(const char *argument, bool &known) {
    known = true;
    if (is(argument, "--rc-count")) {
        experiment::state().countRc = true;
        experiment::state().special = true;
        std::atexit(experiment::printCounters);
    } else if (is(argument, "--alloc=fast")) {
        if (!experiment::openFastAllocator((size_t)64 << 30)) {
            std::fprintf(stderr, "saqut: could not reserve the fast allocator region\n");
            return 2;
        }
    } else if (is(argument, "--perf-map")) {
        experiment::state().perfMap = true;
    } else if (!std::strncmp(argument, "--norc=", 7)) {
        experiment::state().noRc = true;
        experiment::state().special = true;
        if (!experiment::openRegion((size_t)std::strtoull(argument + 7, nullptr, 10))) {
            std::fprintf(stderr, "saqut: could not map the norc region\n");
            return 2;
        }
        std::atexit(experiment::printCounters);
    } else {
        known = false;
    }
    return std::nullopt;
}
#endif

std::optional<int> parseFlag(const char *argument, CommandLine &line) {
    if (parseSwitch(argument, line))
        return std::nullopt;
    bool known = false;
    if (auto code = parseRuntimeFlag(argument, known); code || known)
        return code;
#ifdef SAQUT_EXPERIMENT
    if (auto code = parseExperimentFlag(argument, known); code || known)
        return code;
#endif
    if (is(argument, "-h") || is(argument, "--help")) {
        printUsage();
        return 0;
    }
    std::fprintf(stderr, "saqut: unknown option %s\n", argument);
    return 2;
}

void takeProgramArguments(int argc, char **argv, int first, CommandLine &line) {
    // mutation 384: a later `--` is swallowed as well
    for (int i = first; i < argc; ++i)
        if (compilerMutation() != 384 || std::strcmp(argv[i], "--") != 0)
            line.programArgs.emplace_back(argv[i]);
}

} // namespace

std::optional<int> parseCommandLine(int argc, char **argv, CommandLine &line) {
    for (int i = 1; i < argc; ++i) {
        if (is(argv[i], "--")) {
            takeProgramArguments(argc, argv, i + 1, line);
            break;
        }
        if (is(argv[i], "-o") && i + 1 < argc)
            line.outPath = argv[++i];
        else if (argv[i][0] == '-') {
            if (auto code = parseFlag(argv[i], line))
                return code;
        } else if (i == 1)
            line.command = argv[i];
        else if (!line.file)
            line.file = argv[i];
        else {
            std::fprintf(stderr, "saqut: extra argument %s\n", argv[i]);
            return 2;
        }
    }
    return std::nullopt;
}

} // namespace saqut::driver
