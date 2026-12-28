// Argument parsing (driver/CommandLine.h).
#include "driver/CommandLine.h"

#include "driver/Usage.h"
#include "runtime/Experiment.h"
#include "runtime/cycles.h"
#include "runtime/heap.h"
#include "support/CompilerMutation.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>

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
    else if (is(argument, "--asm"))
        line.assembly = true;
    else if (is(argument, "--profile"))
        line.profile = true;
    else if (is(argument, "--why"))
        line.why = true;
    else if (is(argument, "--perf"))
        options.perfMap = true;
    else if (is(argument, "--trace"))
        line.trace = true;
    else if (is(argument, "--check"))
        line.checkOnly = true;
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
    if (auto code = parseRuntimeFlag(argument, known); code || known) {
        if (!std::strncmp(argument, "--cycles=", 9))
            line.runtimeFlag = "--cycles";
        return code;
    }
#ifdef SAQUT_EXPERIMENT
    if (auto code = parseExperimentFlag(argument, known); code || known)
        return code;
#endif
    if (is(argument, "-h") || is(argument, "--help")) {
        printUsage();
        return 0;
    }
    if (is(argument, "--version")) {
        std::puts("saqut " SAQUT_VERSION);
        return 0;
    }
    std::fprintf(stderr, "saqut: unknown option %s (%s)\n", argument, kUsageLine);
    return 2;
}

void takeProgramArguments(int argc, char **argv, int first, CommandLine &line) {
    // mutation 384: a later `--` is swallowed as well
    for (int i = first; i < argc; ++i)
        if (compilerMutation() != 384 || std::strcmp(argv[i], "--") != 0)
            line.programArgs.emplace_back(argv[i]);
}

// `-o <output>`, `--fn <name>`, `--cpu <name>`: a value, exactly once; a flag is not a value.
std::optional<int> parseValue(int argc, char **argv, int &i, const char *&value,
                              const char *wanted) {
    const char *flag = argv[i];
    if (i + 1 >= argc || argv[i + 1][0] == '-' || argv[i + 1][0] == '\0') {
        std::fprintf(stderr, "saqut: %s needs %s\n", flag, wanted);
        return 2;
    }
    if (value != nullptr) {
        std::fprintf(stderr, "saqut: %s is given twice\n", flag);
        return 2;
    }
    value = argv[++i];
    return std::nullopt;
}

// `-x` or `--x`; `-3` and `-(1)` are not flags.
bool looksLikeFlag(const char *argument) {
    return argument[0] == '-' &&
           (argument[1] == '-' || std::isalpha(static_cast<unsigned char>(argument[1])));
}

// The first word that is no flag is a command, or the file of `saqut main.sqt`, short for `saqut
// run main.sqt`.
void takeFirstWord(const char *word, CommandLine &line) {
    std::string_view name = word;
    if (name.size() > 4 && name.ends_with(".sqt")) {
        line.command = "run";
        line.file = word;
    } else {
        line.command = word;
    }
}

int reportExtraArgument(const CommandLine &line, const char *argument) {
    if (line.command == "run")
        std::fprintf(stderr,
                     "saqut: extra argument '%s' (program arguments go after `--`: saqut run "
                     "<file.sqt> -- %s)\n",
                     argument, argument);
    else
        std::fprintf(stderr, "saqut: extra argument '%s' (%s)\n", argument, kUsageLine);
    return 2;
}

} // namespace

std::optional<int> parseCommandLine(int argc, char **argv, CommandLine &line) {
    for (int i = 1; i < argc; ++i) {
        std::optional<int> code;
        if (is(argv[i], "--")) {
            takeProgramArguments(argc, argv, i + 1, line);
            break;
        }
        if (is(argv[i], "-o"))
            code = parseValue(argc, argv, i, line.outPath, "a file name: -o <output>");
        else if (is(argv[i], "--live"))
            code = parseValue(argc, argv, i, line.livePath, "a file name: --live <path>");
        else if (is(argv[i], "--runs"))
            code = parseValue(argc, argv, i, line.runs, "a number of runs: --runs <n>");
        else if (is(argv[i], "--fn"))
            code = parseValue(argc, argv, i, line.function, "a function name: --fn <name>");
        else if (is(argv[i], "--cpu"))
            code = parseValue(argc, argv, i, line.cpu, "a processor name: --cpu <name>");
        else if (line.command == "exec" && !line.file && !looksLikeFlag(argv[i]))
            line.file = argv[i]; // the program text, which may start with `-` (`-3`)
        else if (argv[i][0] == '-') {
            line.flag = line.flag ? line.flag : argv[i];
            code = parseFlag(argv[i], line);
        } else if (line.command.empty() && !line.file) // flags may stand before it
            takeFirstWord(argv[i], line);
        else if (!line.file)
            line.file = argv[i];
        else // mutation 463: a second file is dropped silently
            code = compilerMutation() == 463 ? std::nullopt
                                             : std::optional(reportExtraArgument(line, argv[i]));
        if (code)
            return code;
    }
    return std::nullopt;
}

} // namespace saqut::driver
