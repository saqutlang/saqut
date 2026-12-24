// The hover on `as string` of bytes and on `as byte[]` of a string: these conversions look at no
// encoding (DECISIONS.md L-3.11), and the line does not show that.
#pragma once

#include "language/Analysis.h"

namespace saqut::language {

// The hover when `offset` is on the `as ...` of one of these two conversions of `file`.
std::optional<Hover> conversionHoverAt(const compiler::CheckedProgram &checked,
                                       const frontend::SourceFile &file, size_t offset);

} // namespace saqut::language
