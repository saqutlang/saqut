// The runs and their times (driver/BenchCommand.h).
#include "driver/BenchCommand.h"

#include "driver/SqtDriver.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <sys/wait.h>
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
        if (mkdtemp(pattern.data()) != nullptr)
            path_ = pattern;
    }
    Workspace(const Workspace &) = delete;
    ~Workspace() {
        std::error_code ignored;
        if (!path_.empty())
            std::filesystem::remove_all(path_, ignored);
    }
    bool made() const { return !path_.empty(); }
    std::string file(const char *name) const { return path_ + "/" + name; }

  private:
    std::string path_;
};

// Runs in the child: the standard streams, then the program.
[[noreturn]] void becomeProgram(const std::string &errors, std::vector<char *> &argv) {
    int empty = open("/dev/null", O_RDWR);
    int log = open(errors.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    // mutation 469: what the program prints is shown
    bool shown = compilerMutation() == 469;
    if (empty < 0 || log < 0 || dup2(empty, 0) != 0 || (!shown && dup2(empty, 1) != 1) ||
        dup2(log, 2) != 2)
        _exit(126);
    execv(argv[0], argv.data());
    _exit(127);
}

// One timed run: the exit code of the program (128 + the signal that ended it).
int runOnce(const std::string &errors, std::vector<char *> &argv, double &milliseconds) {
    std::fflush(stdout);
    auto begin = std::chrono::steady_clock::now();
    pid_t child = fork();
    if (child == 0)
        becomeProgram(errors, argv);
    int status = 0;
    if (child < 0 || waitpid(child, &status, 0) != child) {
        std::fprintf(stderr, "saqut: cannot start the program: %s\n", std::strerror(errno));
        return 1;
    }
    milliseconds =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
    return WIFSIGNALED(status) ? 128 + WTERMSIG(status) : WEXITSTATUS(status);
}

void printTime(const char *label, double milliseconds) {
    if (milliseconds < 1)
        std::printf("  %-7s %.0f us\n", label, milliseconds * 1000);
    else if (milliseconds < 1000)
        std::printf("  %-7s %.1f ms\n", label, milliseconds);
    else
        std::printf("  %-7s %.2f s\n", label, milliseconds / 1000);
}

int reportFailure(const std::string &errors, int code) {
    std::ifstream log(errors, std::ios::binary);
    for (char c; log.get(c);)
        std::fputc(c, stderr);
    std::fprintf(stderr, "saqut: the program ended with exit code %d; nothing is measured\n", code);
    return code;
}

} // namespace

int benchCommand(const char *path, const backend::JitOptions &options,
                 const std::vector<std::string> &arguments) {
    Workspace workspace;
    if (!workspace.made()) {
        std::fprintf(stderr, "saqut: cannot make a temporary directory: %s\n",
                     std::strerror(errno));
        return 2;
    }
    std::string program = workspace.file("program"), errors = workspace.file("stderr");
    if (int code = sqtBuild(path, options, program.c_str()))
        return code;
    std::vector<char *> argv{program.data()};
    for (const std::string &argument : arguments)
        argv.push_back(const_cast<char *>(argument.c_str()));
    argv.push_back(nullptr);
    std::vector<double> times;
    for (int run = 0; run < kRuns; ++run) {
        double milliseconds = 0;
        int code = runOnce(errors, argv, milliseconds);
        if (code != 0 && compilerMutation() != 468) // mutation 468: a failed run is a sample
            return reportFailure(errors, code);
        times.push_back(milliseconds);
    }
    std::sort(times.begin(), times.end());
    std::printf("%s: %d runs at -O%u\n", path, kRuns, options.optLevel);
    printTime("min", times.front());
    printTime("median", (times[(kRuns - 1) / 2] + times[kRuns / 2]) / 2);
    printTime("max", times.back());
    return 0;
}

} // namespace saqut::driver
