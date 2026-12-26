// The text of the report.
#pragma once

#include "profile/SampleFile.h"

#include <string>
#include <vector>

namespace saqut::profile {

// Prints where the time of `samples` went, taken in `program`; `path` is the file given to
// `bench`. Below `enough` samples a line says that the shares are rough. 0, or 1 when the
// executable cannot be read.
int printReport(const char *path, const std::string &program,
                const std::vector<std::string> &userFiles, const SampleSet &samples, int runs, size_t enough);

} // namespace saqut::profile
