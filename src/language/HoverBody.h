// What stands below a hover's signature: the inside of the struct, class, interface or enum that
// the hovered variable, parameter, field, value or constructor belongs to.
#pragma once

#include "compiler/Compiler.h"
#include "language/Index.h"
#include "language/Signature.h"

#include <string>

namespace saqut::language {

// Empty when the name has no such type. `offset` in `file`: inside a class its privates show.
std::string hoverBody(const compiler::CheckedProgram &checked, const SignatureWriter &writer,
                      const Occurrence &occurrence, const frontend::SourceFile &file,
                      size_t offset);

} // namespace saqut::language
