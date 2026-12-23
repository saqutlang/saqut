// The answers of Analysis as protocol values. Pure functions: no server state.
#pragma once

#include "language/Analysis.h"
#include "language/Positions.h"

#include <llvm/Support/JSON.h>

#include <functional>
#include <string>
#include <vector>

namespace saqut::language {

// The URI of a loaded file.
using UriOf = std::function<std::string(const frontend::SourceFile &, bool isStandard)>;

// A string that may hold broken UTF-8 (a name cut in the middle of a character) as a JSON value.
llvm::json::Value jsonText(std::string_view text);

llvm::json::Value positionJson(Position position);
llvm::json::Value rangeJson(const LineIndex &lines, frontend::SourceSpan span);

// `file` is the file the diagnostic's span points into. The suggestion is a second message line.
llvm::json::Value diagnosticJson(const LineIndex &lines, const frontend::Diagnostic &diagnostic);
// `links`: the client accepts LocationLink (then the whole declaration is sent too).
llvm::json::Value definitionJson(const Definition &definition, const UriOf &uriOf, bool links);
llvm::json::Value locationsJson(const std::vector<Location> &locations, const UriOf &uriOf);
llvm::json::Value hoverJson(const LineIndex &lines, const Hover &hover);
llvm::json::Value symbolsJson(const LineIndex &lines, const std::vector<Symbol> &symbols);
llvm::json::Value signatureHelpJson(const SignatureHelp &help);
llvm::json::Value changesJson(const LineIndex &lines, const std::vector<TextChange> &changes);
// A plain array; a CompletionList with `isIncomplete` when the editor must ask again.
llvm::json::Value completionsJson(const LineIndex &lines,
                                  const std::vector<Completion> &completions,
                                  bool incomplete = false);

} // namespace saqut::language
