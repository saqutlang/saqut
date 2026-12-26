// Running the program that is measured (driver/BenchRun.h).
#include "driver/BenchRun.h"

#include "support/CompilerMutation.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <sys/wait.h>
#include <unistd.h>

namespace saqut::driver {

namespace {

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

} // namespace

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

int reportFailure(const std::string &errors, int code) {
    std::ifstream log(errors, std::ios::binary);
    for (char c; log.get(c);)
        std::fputc(c, stderr);
    std::fprintf(stderr, "saqut: the program ended with exit code %d; nothing is measured\n", code);
    return code;
}

std::vector<char *> programArguments(std::string &program,
                                     const std::vector<std::string> &arguments) {
    std::vector<char *> argv{program.data()};
    for (const std::string &argument : arguments)
        argv.push_back(const_cast<char *>(argument.c_str()));
    argv.push_back(nullptr);
    return argv;
}

void printTime(const char *label, double milliseconds) {
    if (milliseconds < 1)
        std::printf("  %-7s %.0f us\n", label, milliseconds * 1000);
    else if (milliseconds < 1000)
        std::printf("  %-7s %.1f ms\n", label, milliseconds);
    else
        std::printf("  %-7s %.2f s\n", label, milliseconds / 1000);
}

void printTimes(const char *path, unsigned optLevel, std::vector<double> times, const char *how) {
    size_t runs = times.size();
    std::printf("%s: %zu %s at -O%u%s\n", path, runs, runs == 1 ? "run" : "runs", optLevel, how);
    // for a program that draws the runs (saQut's screen); not part of the report
    if (std::getenv("SAQUT_BENCH_RUNS") && runs <= 30)
        for (double milliseconds : times)
            printTime("run", milliseconds);
    std::sort(times.begin(), times.end());
    printTime("min", times.front());
    printTime("median", (times[(runs - 1) / 2] + times[runs / 2]) / 2);
    printTime("max", times.back());
}

} // namespace saqut::driver
