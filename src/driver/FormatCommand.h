// `saqut fmt <file.sqt|folder> [--check]`: formats files in place (format/Formatter.h).
#pragma once

#include <string>

namespace saqut::driver {

// 0: done (`check`: everything is formatted); 1: `check` found files to format; 2: a file is
// broken or cannot be read or written.
int formatCommand(const std::string &path, bool checkOnly);

} // namespace saqut::driver
