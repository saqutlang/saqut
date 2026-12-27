// `saqut lab <file.sqt> [-o report] [--live path] [-- arguments]` (DECISIONS.md K-179): the
// program, measured.
#pragma once

#include "backend/Jit.h"

#include <string>
#include <vector>

namespace saqut::driver {

// Where the measures go; null: the report to stderr, no live pictures.
struct LabFiles {
    const char *report;
    const char *live; // written again and again while the program runs (docs/research/lab-live.md)
};

// Builds the measured program and becomes it: standard streams, signals and the exit code are the
// program's own. Returns only when there is nothing to run.
int labCommand(const char *path, const backend::JitOptions &options, const LabFiles &files,
               const std::vector<std::string> &arguments);

} // namespace saqut::driver
