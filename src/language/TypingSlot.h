// What the tokens in front of the cursor say about the word being typed, where the repaired texts
// (RepairedText.h) cannot: whether a `<` of a type is open and whether a value belongs there.
#pragma once

#include "frontend/SourceFile.h"

#include <cstddef>

namespace saqut::language {

// The word at `offset` is a type argument (`Map<string, Po|`), not the right side of a `<`.
bool opensTypeArguments(const frontend::SourceFile &file, size_t offset);

// The word at `offset` begins an argument of a call: only a value belongs there.
bool beginsArgument(const frontend::SourceFile &file, size_t offset);

} // namespace saqut::language
