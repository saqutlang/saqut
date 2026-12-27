// The text of a hover for one occurrence: the declaration's signature, the concrete types at a
// generic use, or the signature of a built-in name.
#pragma once

#include "language/Analysis.h"
#include "language/Index.h"
#include "language/Signature.h"

#include <string>

namespace saqut::language {

// Empty when nothing is known about the name.
std::string hoverSignature(const compiler::CheckedProgram &checked, const SignatureWriter &writer,
                           const Occurrence &occurrence, std::string &summary);

// An `extern` block is used by its name only in `name.load()`, which no declaration stands behind:
// hovering the name lists its functions.
std::optional<Hover> externBlockHover(const compiler::CheckedProgram &checked,
                                      const SignatureWriter &writer,
                                      const frontend::SourceFile &file, size_t offset);

} // namespace saqut::language
