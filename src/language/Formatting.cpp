// `textDocument/formatting`: the unsaved text as `saqut fmt` would write it (format/Formatter.h).
#include "language/Analysis.h"

#include "format/Formatter.h"

namespace saqut::language {

std::optional<std::string> formattedText(const std::string &text, const std::string &name) {
    format::FormatResult result = format::formatSource(text, name);
    if (!result.ok)
        return std::nullopt;
    return std::move(result.text);
}

} // namespace saqut::language
