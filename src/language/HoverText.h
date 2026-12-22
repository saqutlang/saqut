// The text of a hover for one occurrence: the declaration's signature, the concrete types at a
// generic use, or the signature of a built-in name.
#pragma once

#include "language/Index.h"
#include "language/Signature.h"

#include <string>

namespace saqut::language {

// Empty when nothing is known about the name.
std::string hoverSignature(const compiler::CheckedProgram &checked, const SignatureWriter &writer,
                           const Occurrence &occurrence);

} // namespace saqut::language
