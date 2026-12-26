// The runs and their times (driver/BenchCommand.h).
#include "driver/BenchCommand.h"

#include "driver/BenchProfile.h"
#include "driver/BenchRun.h"
#include "driver/InterruptCleanup.h"
#include "driver/SqtDriver.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <unistd.h>

namespace saqut::driver {

namespace {

constexpr int kRuns = 10;

// The executable and the last run's stderr, gone with the command.
class Workspace {
  public:
    Workspace() {
        std::error_code ignored;
        std::string pattern =
            (std::filesystem::temp_directory_path(ignored) / "saqut-bench-XXXXXX").string();
        if (!makeInterruptSafeDirectory(pattern))
            return;
        path_ = pattern;
    }
    Workspace(const Workspace &) = delete;
    ~Workspace() {
        std::error_code ignored;
        if (path_.empty())
            return;
        std::filesystem::remove_all(path_, ignored);
        keepOnInterrupt();
    }
    bool made() const { return !path_.empty(); }
    std::string file(const char *name) const { return path_ + "/" + name; }

  private:
    std::string path_;
};

} // namespace

int benchCommand(const char *path, const backend::JitOptions &options,
                 const std::vector<std::string> &arguments, bool profile) {
    Workspace workspace;
    if (!workspace.made()) {
        std::fprintf(stderr, "saqut: cannot make a temporary directory: %s\n",
                     std::strerror(errno));
        return 2;
    }
    std::string program = workspace.file("program"), errors = workspace.file("stderr");
    ProfileBuild sampled{workspace.file("profiled"), workspace.file("samples"), {}, 0, {}};
    backend::JitOptions build = options;
    if (profile) {
        build.profileOutput = sampled.samples;
        if (int code = sqtBuildProfiled(path, build, program.c_str(), sampled.program.c_str(),
                                        sampled.files, sampled.compileMilliseconds, sampled.clock))
            return code;
    } else if (int code =
                   sqtBuild(path, build, program.c_str(), nullptr, CheckerWarnings::Hidden)) {
        return code;
    }
    std::vector<char *> argv = programArguments(program, arguments);
    std::vector<double> times;
    for (int run = 0; run < kRuns; ++run) {
        double milliseconds = 0;
        int code = runOnce(errors, argv, milliseconds);
        if (code != 0 && compilerMutation() != 468) // mutation 468: a failed run is a sample
            return reportFailure(errors, code);
        times.push_back(milliseconds);
    }
    std::printf("%s: %d runs at -O%u\n", path, kRuns, options.optLevel);
    // for a program that draws the runs (saQut's screen); not part of the report
    if (std::getenv("SAQUT_BENCH_RUNS"))
        for (double milliseconds : times)
            printTime("run", milliseconds);
    std::sort(times.begin(), times.end());
    printTime("min", times.front());
    printTime("median", (times[(kRuns - 1) / 2] + times[kRuns / 2]) / 2);
    printTime("max", times.back());
    return profile ? reportProfile(path, sampled, errors, arguments) : 0;
}

} // namespace saqut::driver
