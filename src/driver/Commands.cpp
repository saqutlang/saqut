// Command dispatch and what each command accepts (driver/Commands.h).
#include "driver/Commands.h"

#include "backend/CpuTarget.h"
#include "driver/BenchCommand.h"
#include "driver/CommandHints.h"
#include "driver/DocsCommand.h"
#include "driver/ExecCommand.h"
#include "driver/FormatCommand.h"
#include "driver/HirDriver.h"
#include "driver/IrCommand.h"
#include "driver/LabCommand.h"
#include "driver/LintCommand.h"
#include "driver/LirDriver.h"
#include "driver/SqtDriver.h"
#include "driver/TraceCommand.h"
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

// The command and its file.
struct Request {
    const std::string &command;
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
int checkToolFlags(const Request &request) {
    const CommandLine &line = request.line;
    // mutation 929: a flag of another command is silently dropped
    if (compilerMutation() == 929)
        return 0;
    if (line.why && request.command != "ir")
        return mistake("--why belongs to ir: saqut ir <file.sqt> --why");
    if (line.why && (line.assembly || line.options.debugger))
        return mistake("--why does not go with --asm or --debug");
    if (line.options.perfMap && request.command != "run")
        return mistake("--perf belongs to run: perf record saqut run <file.sqt> --perf");
    if (line.trace && (request.command != "build" || !request.isSource()))
        return mistake("--trace belongs to build: saqut build <file.sqt> -o <output> --trace");
    return 0;
}

int checkCpuFlag(const Request &request) {
    const CommandLine &line = request.line;
    if (!line.cpu)
        return 0;
    // mutation 1030: `run` drops --cpu silently
    if (request.command != "build" && request.command != "ir" &&
        !(compilerMutation() == 1030 && request.command == "run"))
        return mistake("--cpu belongs to build and ir: saqut build <file.sqt> -o <output> --cpu v3 "
                       "(run, bench and exec use this computer's processor)");
#ifndef __x86_64__
    return mistake("--cpu chooses among x86-64 processors; this saqut builds for another kind");
#endif
    if (!backend::findCpuTarget(line.cpu)) {
        std::fprintf(stderr, "saqut: unknown --cpu '%s' (%s)\n", line.cpu,
                     backend::cpuTargetNames().c_str());
        return 2;
    }
    return 0;
}

// `build` without --cpu runs on every x86-64 (K-167); `ir` keeps this computer's processor.
backend::JitOptions withTarget(const Request &request) {
    backend::JitOptions options = request.line.options;
    if (request.line.cpu)
        options.cpu = backend::findCpuTarget(request.line.cpu);
#ifdef __x86_64__
    // mutation 1027: `build` without --cpu builds for this computer
    else if (request.command == "build" && compilerMutation() != 1027)
        options.cpu = &backend::defaultCpuTarget();
#endif
    return options;
}

// 1..100000 written in digits; 0 for anything else.
int runCount(const char *text) {
    long count = 0;
    for (const char *c = text; *c; ++c) {
        if (*c < '0' || *c > '9' || (count = count * 10 + (*c - '0')) > 100000)
            return 0;
    }
    return static_cast<int>(count);
}

// `fmt` of a `.sqt` file or a folder; `.hir` and `.lir` keep the compiler developers' printer.
bool isSourceFormat(const Request &request) {
    std::error_code ignored;
    return request.command == "fmt" && request.file &&
           (request.isSource() || std::filesystem::is_directory(request.file, ignored));
}

int checkFlags(const Request &request) {
    const CommandLine &line = request.line;
    if (line.checkOnly && !isSourceFormat(request))
        return mistake("--check belongs to fmt: saqut fmt <file.sqt|folder> --check");
    if (int code = checkToolFlags(request))
        return code;
    if (int code = checkCpuFlag(request))
        return code;
    if (request.command == "lab" && line.options.debugger)
        return mistake("--debug does not go with lab");
    if (line.outPath && request.command != "build" && request.command != "lab")
        return mistake("-o belongs to build: saqut build <file.sqt> -o <output>");
    if (line.livePath && request.command != "lab")
        return mistake("--live belongs to lab: saqut lab <file.sqt> --live <path>");
    if ((line.function || line.assembly) && request.command != "ir")
        return mistake("--fn and --asm belong to ir: saqut ir <file.sqt> [--fn <name>] [--asm]");
    // mutation 510: the flag is silently dropped
    if (line.profile && request.command != "bench" && compilerMutation() != 510)
        return mistake("--profile belongs to bench: saqut bench <file.sqt> --profile");
    if (line.runs && request.command != "bench")
        return mistake("--runs belongs to bench: saqut bench <file.sqt> --runs <n>");
    if (!line.programArgs.empty() && request.command != "run" && request.command != "bench" &&
        request.command != "exec" && request.command != "lab")
        return mistake("arguments after `--` are for a program: saqut run <file.sqt> -- ...");
    if (line.runtimeFlag && request.command != "run" && request.command != "exec")
        return mistake("--cycles only works with run: an executable has its own settings");
    return 0;
}

// `docs [word]` takes no file and no flag.
int docs(const Request &request) {
    if (int code = checkFlags(request))
        return code;
    // mutation 490: a flag is silently dropped
    if (request.line.flag && compilerMutation() != 490)
        return mistake("docs takes no flags: saqut docs [topic|name]");
    return docsCommand(request.file);
}

int help(const Request &request) {
    if (!request.file) {
        printUsage();
        return 0;
    }
    if (isCommandName(request.name())) {
        std::fprintf(stderr, "saqut: there is no help page for '%s'; see `saqut docs cli`\n",
                     request.file);
        return 2;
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
    // only `.lir` is read as LightIR; anything else would fail with its parser's words
    if ((!request.isHeavyIr() && !request.isLightIr()) || access(request.file, R_OK) != 0)
        return reportUnusableFile(request.file);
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
        return hirBuild(request.file, withTarget(request), output);
    if (request.line.trace)
        return traceBuild(request.file, withTarget(request), output);
    return sqtBuild(request.file, withTarget(request), output);
}

int check(const Request &request) {
    if (request.isHeavyIr() || request.isLightIr())
        return mistake("check needs a .sqt file: saqut check <file.sqt>");
    std::error_code ignored;
    if (std::filesystem::is_directory(request.file, ignored))
        return reportFolderForCheck(request.file);
    return sqtCheck(request.file);
}

// `ir` and `bench` work on a source file only.
int inspect(const Request &request) {
    const CommandLine &line = request.line;
    if (request.isHeavyIr() || request.isLightIr()) {
        std::fprintf(stderr, "saqut: %s needs a .sqt file: saqut %s <file.sqt>\n",
                     request.command.c_str(), request.command.c_str());
        return 2;
    }
    if (request.command == "ir")
        return irCommand(request.file, withTarget(request), line.function, line.assembly, line.why);
    int runs = 0; // not given
    if (line.runs && !(runs = runCount(line.runs)))
        return mistake("--runs expects a whole number from 1 to 100000");
    openStandardDescriptors();
    return benchCommand(request.file, line.options, line.programArgs, line.profile, runs);
}

// The laboratory (DECISIONS.md K-179).
int lab(const Request &request) {
    if (!request.isSource())
        return mistake("lab needs a .sqt file: saqut lab <file.sqt> [-o report.txt]");
    openStandardDescriptors();
    return labCommand(request.file, request.line.options,
                      {request.line.outPath, request.line.livePath}, request.line.programArgs);
}

// How the code looks (DECISIONS.md K-186); a file or a folder.
int lint(const Request &request) {
    std::error_code ignored;
    if (!request.isSource() && !std::filesystem::is_directory(request.file, ignored))
        return mistake("lint needs a .sqt file or a folder: saqut lint <file.sqt|folder>");
    return lintCommand(request.file);
}

// The commands that work on one file.
int runFileCommand(const Request &request) {
    const std::string &command = request.command;
    bool known = command == "run" || command == "build" || command == "check" || command == "ir" ||
                 command == "bench" || command == "exec" || command == "fmt" ||
                 command == "lower" || command == "lab" || command == "lint";
    if (!known)
        return reportUnknownCommand(command.c_str(), kUsageLine);
    if (!request.file) {
        if (command == "exec")
            return mistake("exec needs a program text: saqut exec \"<text>\"");
        if (command == "fmt" || command == "lint") {
            std::fprintf(stderr, "saqut: %s needs a file or a folder: saqut %s <file.sqt|folder>\n",
                         command.c_str(), command.c_str());
            return 2;
        }
        std::fprintf(stderr, "saqut: %s needs a file: saqut %s <file.sqt>%s\n", command.c_str(),
                     command.c_str(), command == "build" ? " -o <output>" : "");
        return 2;
    }
    if (int code = checkFlags(request))
        return code;
    if (command == "exec")
        return execCommand(request.file, request.line.options, request.line.dumpLIR,
                           request.line.timing, request.line.programArgs);
    if (command == "run")
        return run(request);
    if (command == "build")
        return build(request);
    if (command == "check")
        return check(request);
    if (command == "ir" || command == "bench")
        return inspect(request);
    if (command == "lab")
        return lab(request);
    if (command == "lint")
        return lint(request);
    if (isSourceFormat(request))
        return formatCommand(request.file, request.line.checkOnly);
    if (command == "fmt" &&
        ((!request.isHeavyIr() && !request.isLightIr()) || access(request.file, R_OK) != 0))
        return reportUnusableFile(request.file);
    if (command == "fmt")
        return request.isHeavyIr() ? hirFmt(request.file) : lirFmt(request.file);
    if (!request.isHeavyIr())
        return mistake("lower needs a .hir file");
    return hirLower(request.file);
}

} // namespace

int runCommand(const CommandLine &line) {
    Request request{line.command, line.file, line};
#ifdef SAQUT_EXPERIMENT
    if (request.command == "fastalloctest")
        return experiment::fastAllocatorSelfTest() ? 1 : 0;
#endif
    if (request.command.empty()) {
        if (line.flag) {
            std::fprintf(stderr, "saqut: %s needs a file: saqut run <file.sqt> %s\n", line.flag,
                         line.flag);
            return 2;
        }
        printUsage();
        return 2;
    }
    if (request.command == "help")
        return help(request);
    if (request.command == "docs")
        return docs(request);
    return runFileCommand(request);
}

} // namespace saqut::driver
