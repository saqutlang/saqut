// The sampled runs (driver/BenchProfile.h).
#include "driver/BenchProfile.h"

#include "driver/BenchRun.h"
#include "profile/Printer.h"
#include "profile/SampleFile.h"
#include "support/CompilerMutation.h"

#include <cstdio>
#include <filesystem>
#include <iterator>

namespace saqut::driver {

namespace {

// With 200 samples the standard error of a share is at most 3.5 points (sqrt(0.25 / 200)).
constexpr size_t kEnoughSamples = 200;
constexpr int kMostRuns = 10;
constexpr double kMostMilliseconds = 10000; // of sampled runs: a slow program is not repeated

constexpr const char *kStageNames[] = {"read and parse", "type check",    "HeavyIR, LightIR",
                                       "to LLVM IR",     "LLVM optimize", "machine code",
                                       "link"};
static_assert(std::size(kStageNames) == static_cast<size_t>(CompileStage::Count));

void printCompileStages(const ProfileBuild &build) {
    printTime("compile", build.compileMilliseconds);
    for (size_t i = 0; i < std::size(kStageNames); ++i)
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
                  const std::vector<std::string> &arguments) {
    std::string program = build.program;
    std::vector<char *> argv = programArguments(program, arguments);
    profile::SampleSet samples;
    double spent = 0;
    for (int run = 0; run < kMostRuns && spent < kMostMilliseconds; ++run) {
        double milliseconds = 0;
        if (int code = runOnce(errors, argv, milliseconds))
            return reportFailure(errors, code);
        spent += milliseconds;
        if (!profile::readSamples(build.samples, samples)) {
            std::fprintf(stderr, "saqut: the profiled program left no samples\n");
            return 1;
        }
        std::error_code ignored; // the next run makes its own file
        std::filesystem::remove(build.samples, ignored);
        // mutation 515: a single run, however few samples it gave
        if (samples.records.size() >= kEnoughSamples || compilerMutation() == 515)
            break;
    }
    std::printf("\n");
    printCompileStages(build);
    std::printf("\n");
    return profile::printReport(path, build.program, build.files, samples, kEnoughSamples);
}

} // namespace saqut::driver
