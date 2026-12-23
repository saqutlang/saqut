// One timed run of a built program, as `bench` does it: empty stdin, stdout discarded, stderr
// kept for the report of a failure.
#pragma once

#include <string>
#include <vector>

namespace saqut::driver {

// The exit code of the program (128 + the signal that ended it).
int runOnce(const std::string &errors, std::vector<char *> &argv, double &milliseconds);

// What the program wrote to stderr, and that nothing is measured; returns `code`.
int reportFailure(const std::string &errors, int code);

// argv of the program: `program` must outlive it.
std::vector<char *> programArguments(std::string &program,
                                     const std::vector<std::string> &arguments);

void printTime(const char *label, double milliseconds);

} // namespace saqut::driver
