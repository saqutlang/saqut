// Token: kind, location, a view of the source text and flags. Whitespace and comments are tokens
// too (trivia); all tokens together reproduce the source exactly (lossless, for the LSP). Issue
// #311 step 2.
#pragma once

#include "frontend/SourceSpan.h"

#include <cstdint>
#include <string_view>

namespace saqut::frontend {

enum class TokenKind {
#define TOKEN(name) name,
#define KEYWORD(name, text) name,
#define RESERVED(name, text) name,
#define PUNCT(name, text) name,
#include "frontend/TokenKinds.def"
};

struct Token {
    TokenKind kind = TokenKind::EndOfFile;
    SourceSpan span;
    std::string_view text;
    uint64_t integerValue = 0; // IntegerLiteral
    bool wide = false;         // IntegerLiteral above the u64 range: only a `decimal` holds it
    double doubleValue = 0;    // DoubleLiteral
    bool newlineBefore =
        false; // there is a line break since the previous significant token (trivia included)
    bool joinedGreater = false; // `>`: a `>` follows immediately (the `>>` spelling)
    bool documentation = false; // `///` documentation comment (LineComment)

    bool isTrivia() const {
        return kind == TokenKind::Whitespace || kind == TokenKind::LineComment ||
               kind == TokenKind::BlockComment;
    }
};

std::string_view tokenKindName(TokenKind kind); // `Identifier`, `LeftParen` (dumps and tests)
std::string_view
tokenKindSpelling(TokenKind kind);  // `(`, `let`; a description for kinds without a fixed spelling
bool isTypeKeyword(TokenKind kind); // bool byte int uint long ulong double decimal string
bool isReservedKeyword(TokenKind kind);
// The keyword/reserved word matching an identifier text; Identifier if there is none.
TokenKind keywordKind(std::string_view text);

} // namespace saqut::frontend
