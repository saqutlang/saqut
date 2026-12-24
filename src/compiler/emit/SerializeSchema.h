// The type of a serialized value as a text: what the runtime walks a value by and what the digest
// of the format covers (DECISIONS.md K-157, runtime/serialize.cpp).
#pragma once

#include "compiler/Types.h"

#include <string>

namespace saqut::compiler::emit {

// `type` is concrete and plain data (check/Serializable.h). The same for every build and machine:
//   b y i u l m f d s   bool byte int uint long ulong double decimal string
//   [T  ?T              array, opt
//   {name:T,...}        struct, in field order
//   @n;                 the n-th struct of the text again (a type that contains itself)
//   <Name=n,...>        enum
std::string serializeSchema(Ty type);

} // namespace saqut::compiler::emit
