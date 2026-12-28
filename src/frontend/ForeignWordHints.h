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

// `and`, `or` and `elif`: what saQut writes (`&&`, `||`, `else if`); empty for any other word.
std::string_view operatorOrBranchFor(std::string_view word);
std::string foreignOperatorHint(std::string_view word);

// Whether the file declares or imports `word` as a name of its own: no hint about it then.
bool declaresWord(const std::vector<Token> &tokens, std::string_view word);

// `println(...)` and `len(x)`, unknown functions of other languages; `argument` is the name
// `len` was given, empty if it was not a plain name. Empty for any other word.
std::string foreignCallHint(std::string_view function, size_t arguments, std::string_view argument);

// A member other languages have on a `string` or an array (`substring`, `append`); `type` is the
// receiver's type as written in diagnostics. Empty for any other member or type.
std::string foreignMemberHint(std::string_view type, std::string_view member);

} // namespace saqut::frontend
