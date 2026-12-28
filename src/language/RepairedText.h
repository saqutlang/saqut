// A file that is being typed rarely parses (`a.` and a line end, `foo(a.`, an open block). The
// completion and the signature help check a few repaired forms of it with a placeholder name at
// the cursor until the checker reaches the placeholder.
#pragma once

#include "compiler/Compiler.h"

#include <string>
#include <string_view>
#include <vector>

namespace saqut::language {

// `text` with the word at `offset` replaced by compiler::kProbeName, in the repaired forms.
std::vector<std::string> repairedTexts(std::string_view text, size_t offset);

// For a broken statement no repair mends (a call with arguments missing): everything in front of
// the statement, then the placeholder alone, so that the names in scope are still found.
std::string bareStatementText(std::string_view text, size_t offset);

// Checks the program of `original` again with `replacement` as the text of the file `path`.
compiler::CheckedProgram checkWith(const compiler::CheckedProgram &original,
                                   const std::string &path, const std::string &replacement);

} // namespace saqut::language
