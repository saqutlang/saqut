// The .hir lexer: turns the text into a Token sequence (the first stage of Parser.cpp).
// Line ends are tokens (instructions are line based); `;` comments are dropped. Format:
// docs/ARCHITECTURE.md §3.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace saqut::hir::detail {

enum class TokenKind : uint8_t {
    EndOfFile,
    Newline,
    Identifier,
    Local,    // %ad
    Variable, // $ad
    Global,   // @ad
    Number,
    String,
    Punctuation,
};

struct Token {
    TokenKind kind = TokenKind::EndOfFile;
    std::string text;
    unsigned line = 0;
    unsigned column = 0;
};

// Parse error: Parser.cpp turns it into the "line:column: message" form
struct ParseError {
    unsigned line;
    unsigned column;
    std::string message;
};

bool isDigit(char c);

// Throws ParseError on an invalid character or an unterminated string
std::vector<Token> tokenize(const std::string &source);

} // namespace saqut::hir::detail
