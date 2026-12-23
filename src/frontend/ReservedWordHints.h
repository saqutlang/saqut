// What to write instead of a reserved word used where the language has no construct for it: the
// message and the `hint:` line of the diagnostic.
#pragma once

#include "frontend/Token.h"

#include <string>
#include <string_view>

namespace saqut::frontend {

// Empty when the language has nothing that does what the word asks for (`unsafe`), and for a token
// that is not a reserved word.
std::string_view reservedWordHint(TokenKind kind);

// The message for a construct that is skipped. A reserved word the language does have a construct
// for is only in the wrong place; for anything else `what` is the subject of "... not supported
// yet".
std::string skippedMessage(std::string_view what, const Token &token);

} // namespace saqut::frontend
