// Command dispatch and what each command accepts (driver/Commands.h).
#include "driver/Commands.h"

#include "driver/HirDriver.h"
#include "driver/LirDriver.h"
#include "driver/SqtDriver.h"
#include "driver/Usage.h"
#include "runtime/Experiment.h"
#include "support/CompilerMutation.h"

#include <cstdio>
#include <fcntl.h>
#include <filesystem>
#include <string_view>
#include <unistd.h>

namespace saqut::driver {

namespace {

// What a command is run with: the file may come from the shorthand.
struct Request {
    std::string command;
    const char *file = nullptr;
    const CommandLine &line;

    std::string_view name() const { return file ? file : ""; }
    bool isSource() const { return name().size() > 4 && name().ends_with(".sqt"); }
    bool isHeavyIr() const { return name().size() > 4 && name().ends_with(".hir"); }
    bool isLightIr() const { return name().size() > 4 && name().ends_with(".lir"); }
};

int mistake(const char *message) {
    std::fprintf(stderr, "saqut: %s\n", message);
    return 2;
}

// A closed standard descriptor would be taken by the next file opened, and what is printed would
// be written into it.
void openStandardDescriptors() {
    int descriptor = open("/dev/null", O_RDWR);
    while (descriptor >= 0 && descriptor <= 2)
        descriptor = dup(descriptor);
    if (descriptor > 2)
        close(descriptor);
}

// The flags that mean nothing to this command: silently dropping them would hide a mistake.
int checkFlags(const Request &request) {
    const CommandLine &line = request.line;
    if (line.outPath && request.command != "build")
        return mistake("-o belongs to build: saqut build <file.sqt> -o <output>");
    if (!line.programArgs.empty() && request.command != "run")
        return mistake("arguments after `--` are for a program: saqut run <file.sqt> -- ...");
    if (line.runtimeFlag && request.command == "build")
        return mistake("--cycles only works with run: an executable has its own settings");
    return 0;
}

int help(const Request &request) {
    if (!request.file) {
        printUsage();
        return 0;
    }
    if (request.name() != "dev")
        return mistake("unknown help topic (saqut help, saqut help dev)");
    printDeveloperUsage();
    return 0;
}

int run(const Request &request) {
    const CommandLine &line = request.line;
    std::error_code ignored;
    if (std::filesystem::is_directory(request.file, ignored)) {
        std::fprintf(stderr, "saqut: cannot open file '%s': it is a directory\n", request.file);
        return 2;
    }
    if (request.isSource())
        return sqtRun(request.file, line.options, line.dumpLIR, line.timing, line.dumpHir,
                      line.programArgs);
    if (request.isHeavyIr())
        return hirRun(request.file, line.options, line.dumpLIR, line.timing);
    return lirRun(request.file, line.options, line.dumpLIR, line.timing);
}

int build(const Request &request) {
    if (request.isLightIr())
        return mistake("build needs a .sqt file: saqut build <file.sqt> -o <output>");
    if (!request.line.outPath) // mutation 464: an output name is made up
        if (compilerMutation() != 464)
            return mistake("build needs an output name: saqut build <file.sqt> -o <output>");
    const char *output = request.line.outPath ? request.line.outPath : "a.out";
    openStandardDescriptors();
    if (request.isHeavyIr())
        return hirBuild(request.file, request.line.options, output);
    return sqtBuild(request.file, request.line.options, output);
}

int check(const Request &request) {
    if (request.isHeavyIr() || request.isLightIr())
        return mistake("check needs a .sqt file: saqut check <file.sqt>");
    return sqtCheck(request.file);
}

// The commands that work on one file.
int runFileCommand(const Request &request) {
    const std::string &command = request.command;
    bool known = command == "run" || command == "build" || command == "check" || command == "fmt" ||
                 command == "lower";
    if (!known) {
        std::fprintf(stderr,
                     "saqut: unknown command '%s' (run, build, check, lsp, dap, help; %s)\n",
                     command.c_str(), kUsageLine);
        return 2;
    }
    if (!request.file) {
        std::fprintf(stderr, "saqut: %s needs a file: saqut %s <file.sqt>%s\n", command.c_str(),
                     command.c_str(), command == "build" ? " -o <output>" : "");
        return 2;
    }
    if (int code = checkFlags(request))
        return code;
    if (command == "run")
        return run(request);
    if (command == "build")
        return build(request);
    if (command == "check")
        return check(request);
    if (command == "fmt")
        return request.isHeavyIr() ? hirFmt(request.file) : lirFmt(request.file);
    if (!request.isHeavyIr())
        return mistake("lower needs a .hir file");
    return hirLower(request.file);
}

} // namespace

int runCommand(const CommandLine &line) {
    Request request{line.command, line.file, line};
    // `saqut main.sqt` is shorthand for `saqut run main.sqt`
    if (!request.file && request.command.size() > 4 && request.command.ends_with(".sqt")) {
        request.file = line.command.c_str();
        request.command = "run";
    }
#ifdef SAQUT_EXPERIMENT
    if (request.command == "fastalloctest")
        return experiment::fastAllocatorSelfTest() ? 1 : 0;
#endif
    if (request.command.empty()) {
        printUsage();
        return 2;
    }
    if (request.command == "help")
        return help(request);
    return runFileCommand(request);
}

} // namespace saqut::driver
