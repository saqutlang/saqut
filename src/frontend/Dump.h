// Deterministic text dumps used by golden tests (and later by the `saqut tokens/ast` commands,
// #325): token dump, diagnostics dump and an expression printer for print-parse round trips.
// Library functions only, there is no CLI here (issue #311 step 7).
#pragma once

#include "frontend/Diagnostic.h"
#include "frontend/SourceFile.h"
#include "frontend/SyntaxTree.h"

#include <string>
#include <string_view>

namespace saqut::frontend {

// Quotes `text` and escapes `"`, `\` and control characters (`\n`, `\r`, `\t`).
std::string escapeDumpText(std::string_view text);

// One line per non-trivia token: `line:column Kind "text"`; ends with the EndOfFile token.
// Lexer diagnostics are not part of the dump (they belong to the diagnostics dump).
std::string dumpTokens(const SourceFile &file);

// One line per diagnostic: `line:column severity Code message` (the suggestion follows as `  hint:
// ...`).
std::string dumpDiagnostics(const DiagnosticSink &sink, const SourceFile &file);

// Prints expression and type nodes back to source text. Returns false (and an empty string) when
// the tree contains a node kind that needs statement printing (lambda, catch/else, if/while/for).
bool printExpression(const SyntaxNode &node, std::string &output);

} // namespace saqut::frontend
