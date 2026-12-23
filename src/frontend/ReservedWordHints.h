// What to write instead of a reserved word used where the language has no construct for it: the
// `hint:` line of the "is reserved and not supported yet" diagnostic.
#pragma once

#include "frontend/Token.h"

#include <string_view>

namespace saqut::frontend {

// Empty when the language has nothing that does what the word asks for (`unsafe`), and for a token
// that is not a reserved word.
std::string_view reservedWordHint(TokenKind kind);

} // namespace saqut::frontend
