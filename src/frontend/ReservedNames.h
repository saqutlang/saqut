// The words kept for later (DECISIONS.md K-150) as names. One that can be written bare (a
// variable, parameter, function, type, import) is reserved; one that is only reached through a dot
// (field, method, enum value) is free. This pass tells the two apart before parsing.
#pragma once

#include "frontend/Diagnostic.h"
#include "frontend/Token.h"

#include <unordered_set>
#include <vector>

namespace saqut::frontend {

// Whether the word is one of those of K-150.
bool isLaterWord(TokenKind kind);

// `tokens` are those without trivia. The declarations of members and the named fields of literals
// become ordinary names; so does every use of a word that was declared as a bare name, which is
// reported there once, so that one mistake does not become a flood of syntax errors. Returns the
// words the file declares as members.
std::unordered_set<TokenKind> readLaterWordNames(std::vector<Token> &tokens, DiagnosticSink &sink);

} // namespace saqut::frontend
