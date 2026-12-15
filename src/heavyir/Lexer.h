// .hir sözcük çözümleyicisi: metni Token dizisine çevirir (Parser.cpp'nin ilk aşaması).
// Satır sonları token'dır (komutlar satır tabanlı); `;` yorumları atılır. Biçim:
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

// Ayrıştırma hatası: Parser.cpp "satır:sütun: mesaj" biçimine çevirir
struct ParseError {
    unsigned line;
    unsigned column;
    std::string message;
};

bool isDigit(char c);

// Geçersiz karakterde veya kapanmamış string'de ParseError fırlatır
std::vector<Token> tokenize(const std::string &source);

} // namespace saqut::hir::detail
