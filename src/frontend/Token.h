// Token: tür, konum, kaynak metni görünümü ve bayraklar. Boşluk ve yorumlar da token'dır (trivia);
// tüm token'ların birleşimi kaynağı birebir verir (kayıpsız, LSP için). Issue #311 adım 2.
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
    uint64_t integerValue = 0;  // IntegerLiteral
    double doubleValue = 0;     // DoubleLiteral
    bool newlineBefore = false; // önceki anlamlı token ile arasında satır sonu var (trivia dahil)
    bool joinedGreater = false; // `>`: hemen ardından bitişik bir `>` geliyor (`>>` yazımı)
    bool documentation = false; // `///` belge yorumu (LineComment)

    bool isTrivia() const {
        return kind == TokenKind::Whitespace || kind == TokenKind::LineComment ||
               kind == TokenKind::BlockComment;
    }
};

std::string_view tokenKindName(TokenKind kind); // `Identifier`, `LeftParen` (döküm ve testler)
std::string_view
tokenKindSpelling(TokenKind kind);  // `(`, `let`; sabit yazımı olmayanlar için açıklama
bool isTypeKeyword(TokenKind kind); // bool byte int uint long ulong double string
bool isReservedKeyword(TokenKind kind);
// Tanımlayıcı metnine karşılık gelen anahtar kelime/ayrılmış kelime; yoksa Identifier.
TokenKind keywordKind(std::string_view text);

} // namespace saqut::frontend
