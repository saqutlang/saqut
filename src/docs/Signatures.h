// The names the signatures of a reference page declare: the code that starts a list item or the
// first cell of a table row (`- `int pid()``, `| `first()`, `last()` | ... |`).
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace saqut::docs {

std::vector<std::string> signatureNames(std::string_view markdown);

} // namespace saqut::docs
