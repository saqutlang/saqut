// The numbers of `saqut lint`.
#pragma once

#include <cstddef>

namespace saqut::lint {

constexpr size_t kMaxFunctionLines = 80; // signature and closing brace included
constexpr size_t kMaxFileLines = 1000;
constexpr size_t kMaxParameters = 6;
constexpr size_t kMaxNesting = 4; // `if` and loops inside each other

} // namespace saqut::lint
