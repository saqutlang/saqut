// `saqut lint <file.sqt|folder>`: reports how the code looks (lint/Lint.h), changes nothing.
#pragma once

#include <string>

namespace saqut::driver {

// 0: nothing found; 1: findings; 2: a file cannot be read or does not parse.
int lintCommand(const std::string &path);

} // namespace saqut::driver
