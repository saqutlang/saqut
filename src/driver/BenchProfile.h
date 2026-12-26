// `saqut bench --profile` (K-146): after the timed runs the sampling executable is run until it has
// given enough samples; then the report (profile/) is printed.
#pragma once

#include "support/CompileClock.h"

#include <string>
#include <vector>

namespace saqut::driver {

struct ProfileBuild {
    std::string program;            // the sampling executable
    std::string samples;            // the file it writes, the path it was built with
    std::vector<std::string> files; // the program's own source files
    double compileMilliseconds = 0;
    CompileClock clock; // of the first executable
};

struct SamplingPlan {
    int runs = 0;  // exactly this many sampled runs; 0: up to ten, until there are enough samples
    int timed = 0; // the runs before them; 0 when there were none: the sampled runs are timed too
};

// 0, or the exit code of a run that failed.
int reportProfile(const char *path, const ProfileBuild &build, const std::string &errors,
                  const std::vector<std::string> &arguments, unsigned optLevel,
                  const SamplingPlan &plan);

} // namespace saqut::driver
