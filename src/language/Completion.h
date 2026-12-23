// completionsAt: the file is checked once more with a placeholder name at the cursor
// (CompletionSource.cpp), and the answer is listed from what the checker noted there
// (CompletionList.cpp).
#pragma once

#include "compiler/Compiler.h"
#include "language/Analysis.h"

#include <optional>
#include <string>
#include <vector>

namespace saqut::language {

// Inside the quotes of an import path; nullopt everywhere else.
std::optional<std::vector<Completion>> importPathCompletions(const frontend::SourceFile &file,
                                                             size_t offset);
// `name` as written between the quotes of an import path; nullopt when it cannot be written there.
std::optional<std::string> writtenImportPath(const std::string &name);
std::vector<Completion> listCompletions(const compiler::CheckedProgram &checked);
// Where no placeholder is reached (top level, a badly broken file): the file's names and keywords.
std::vector<Completion> topLevelCompletions(const compiler::CheckedProgram &checked, size_t module);

} // namespace saqut::language
