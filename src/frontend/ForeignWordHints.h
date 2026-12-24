// Words of other languages (`var`, `final`, `def`, ...) where saQut code already fails: what to
// write instead. None of them is reserved, so a valid program never gets here (DECISIONS.md
// K-137 keeps the lexer unaware of them).
#pragma once

#include "frontend/Token.h"

#include <string>
#include <string_view>
#include <vector>

namespace saqut::frontend {

// `let` for `var` and `auto`, `const` for `final` and `val`; empty for any other word.
std::string_view declarationKeywordFor(std::string_view word);

struct ForeignDeclarationHint {
    std::string text;
    std::string_view keyword; // what replaces the word
};

// The hint of `word name ...`, where `tokens[name]` is the declared name (`var x = 1`).
ForeignDeclarationHint foreignDeclarationHint(std::string_view word,
                                              const std::vector<Token> &tokens, size_t name);

// `func`, `function` or `def`, which other languages write before a function.
bool isForeignFunctionWord(std::string_view word);
std::string_view foreignFunctionHint();

} // namespace saqut::frontend
