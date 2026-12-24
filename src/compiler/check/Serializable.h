// The constraint `Serializable` (DECISIONS.md K-157): plain data, the types `serialize` writes.
#pragma once

#include "compiler/Types.h"

#include <string>

namespace saqut::compiler {

// Empty when `type` is plain data: numbers, bool, string, decimal, enums, structs, arrays and opts
// of them. Otherwise where the offending part stands and what it is, for example
// "Node.owner : Panel is a class".
std::string serializeProblem(Ty type);

} // namespace saqut::compiler
