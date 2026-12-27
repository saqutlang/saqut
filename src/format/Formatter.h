// The formatter of `saqut fmt` (DECISIONS.md K-187): text in, formatted text or "broken file" out.
// It knows nothing about the file system. Only blanks and line breaks change.
#pragma once

#include <string>
#include <string_view>

namespace saqut::format {

struct FormatResult {
    bool ok = false;
    std::string text;  // the formatted text (ok)
    std::string error; // diagnostics, one per line, each with its place (not ok)
};

// `bytes` is the content of a `.sqt` file; `name` only appears in the error text.
FormatResult formatSource(std::string_view bytes, const std::string &name);

} // namespace saqut::format
