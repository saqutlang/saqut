// The places where the grammar allows only a few words and the checker cannot be asked: the start
// of a class member, after `extends` and `implements`, the types of an `extern` block, and the
// enum values after `case`.
#pragma once

#include "compiler/Compiler.h"
#include "language/Analysis.h"

#include <optional>
#include <vector>

namespace saqut::language {

// The list of such a place; nullopt everywhere else.
std::optional<std::vector<Completion>> contextCompletions(const compiler::CheckedProgram &checked,
                                                          const frontend::SourceFile &file,
                                                          size_t offset);

// The types a file can name, for the places where only a type stands.
std::vector<Completion> typeCompletions(const compiler::CheckedProgram &checked, size_t module);

// Where an enum is wanted (`case |`, `= |`, `== |`, an argument, `return |`): `Color.Red` and the
// rest, sorted in front of the names. `patched` is the check that reached the placeholder.
void addEnumValues(std::vector<Completion> &result, const compiler::CheckedProgram &patched,
                   const frontend::SourceFile &file, size_t offset);

} // namespace saqut::language
