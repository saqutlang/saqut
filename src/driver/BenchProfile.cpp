// The sampled runs (driver/BenchProfile.h).
#include "driver/BenchProfile.h"

#include "driver/BenchRun.h"
#include "profile/Printer.h"
#include "profile/SampleFile.h"
#include "support/CompilerMutation.h"

#include <cstdio>
#include <filesystem>

namespace saqut::driver {

namespace {

// With 200 samples the standard error of a share is at most 3.5 points (sqrt(0.25 / 200)).
constexpr size_t kEnoughSamples = 200;
constexpr int kMostRuns = 10;                // when no number of runs is given
constexpr double kMostMilliseconds = 10000; // of those runs: a slow program is not repeated

void printCompileStages(const ProfileBuild &build) {
    printTime("compile", build.compileMilliseconds);
    for (size_t i = 0; i < kStageNames.size(); ++i)
        std::printf("    %-20s %8.1f ms\n", kStageNames[i],
                    build.clock.milliseconds(static_cast<CompileStage>(i)));
    std::printf("    functions compiled   %8zu   (%zu yours, %zu std, %zu generated)\n",
                build.clock.userFunctions + build.clock.standardFunctions +
                    build.clock.generatedFunctions,
                build.clock.userFunctions, build.clock.standardFunctions,
                build.clock.generatedFunctions);
}

} // namespace

int reportProfile(const char *path, const ProfileBuild &build, const std::string &errors,
                  const std::vector<std::string> &arguments, unsigned optLevel,
                  const SamplingPlan &plan) {
    std::string program = build.program;
    std::vector<char *> argv = programArguments(program, arguments);
    profile::SampleSet samples;
    int runs = 0;
    double spent = 0;
    std::vector<double> times;
    while (plan.runs ? runs < plan.runs : runs < kMostRuns && spent < kMostMilliseconds) {
        // mutation 1191: ten sampled runs at most, whatever number is asked for
        if (runs == kMostRuns && compilerMutation() == 1191)
            break;
        double milliseconds = 0;
        if (int code = runOnce(errors, argv, milliseconds))
            return reportFailure(errors, code);
        spent += milliseconds;
        times.push_back(milliseconds);
        ++runs;
        if (!profile::readSamples(build.samples, samples)) {
            std::fprintf(stderr, "saqut: the profiled program left no samples\n");
            return 1;
        }
        std::error_code ignored; // the next run makes its own file
        std::filesystem::remove(build.samples, ignored);
        // mutation 515: a single run, however few samples it gave
        if ((!plan.runs && samples.records.size() >= kEnoughSamples) || compilerMutation() == 515)
            break;
    }
    if (!plan.timed)
        printTimes(path, optLevel, times, ", measured with the profiler");
    int all = plan.timed + runs;
    if (plan.timed)
        std::printf("  the program ran %d times: %d timed, %d sampled\n", all, plan.timed, runs);
    else
        std::printf("  the program ran %d %s, sampled and timed at once\n", all,
                    all == 1 ? "time" : "times");
    std::printf("\n");
    printCompileStages(build);
    std::printf("\n");
    return profile::printReport(path, build.program, build.files, samples, runs, kEnoughSamples);
}

} // namespace saqut::driver
