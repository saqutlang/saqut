// What the .hir and .sqt test runners share: the files of a test directory, `OUTPUT:`-style
// directive lines, running a program in its own process and counting checks.
#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace saqut::driver {

struct ProcessResult {
    int code = 0; // 128 + signal for a killed process
    std::string out, err;
    long peakRssMb = 0;
};

// Runs `program` in a forked process with captured output: a panic ends only that process and the
// leak counter of every run starts clean.
ProcessResult runInChild(const std::function<int()> &program);

std::vector<std::string> splitLines(const std::string &text);

// The files of `directory` with the extension, sorted; empty when there is no such directory.
std::vector<std::filesystem::path> listFiles(const std::filesystem::path &directory,
                                             const char *extension);

// When `line` starts with `tag`: the rest of the line in `value`.
bool takeDirective(const std::string &line, const char *tag, std::string &value);

// Whether a line that no directive rule took was probably meant as one: a comment (`marker`) that
// starts with a name of `names` written a little differently (`NOLEAK`, `OUTPUT 1`, `output:`,
// `STDERR_HAS:`).
bool looksLikeDirective(const std::string &line, const char *marker,
                        const std::vector<std::string> &names);

struct TestReport {
    const char *prefix = ""; // in front of the name of a failed check
    int checks = 0, failures = 0;
    void check(bool ok, const std::string &what, const std::string &detail);
};

} // namespace saqut::driver
