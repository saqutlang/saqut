// Lexer: kaynağı kayıpsız token akışına çevirir (boşluk ve yorumlar trivia token'ıdır). Hatalı
// girdide durmaz: geçersiz sözcük TokenKind::Error olur, tanı sink'e yazılır, her çağrı en az 1
// bayt ilerler. Issue #311 adım 2; yazım kuralları #309 tur 1–4.
#pragma once

#include "frontend/Diagnostic.h"
#include "frontend/SourceFile.h"
#include "frontend/Token.h"

#include <string>
#include <vector>

namespace saqut::frontend {

class Lexer {
  public:
    Lexer(const SourceFile &file, DiagnosticSink &sink);

    // Sıradaki token (trivia dahil). Dosya bitince EndOfFile'ı tekrar tekrar döndürür.
    Token next();
    // Sonsuz döngü koruması sayacı: bir token hiç ilerlemeden döndüyse artar (olmaması gerekir;
    // testler 0 bekler).
    size_t guardTrips() const { return guardTrips_; }

  private:
    int peek(size_t offset = 0) const;
    Token make(TokenKind kind, size_t begin) const;
    void report(DiagnosticCode code, size_t begin, size_t end, std::string message,
                std::string suggestion = {});

    Token lexWhitespace();
    Token lexLineComment();
    Token lexBlockComment();
    Token lexIdentifier();
    Token lexOperator();
    Token lexUnexpected();
    Token lexNumber();
    Token lexString();
    // lexString yardımcıları (LexerString.cpp)
    bool scanEscape();
    bool scanBrace(char brace);

    const SourceFile &file_;
    std::string_view text_;
    DiagnosticSink &sink_;
    size_t position_ = 0;
    bool newlineSeen_ = false;
    size_t guardTrips_ = 0;
};

// Tüm akış (trivia ve sondaki EndOfFile dahil).
std::vector<Token> lexAll(const SourceFile &file, DiagnosticSink &sink);

// Geçerli bir StringLiteral token metninin (tırnaklar dahil) çözülmüş değeri: kaçışlar açılır,
// `{{`→`{`, `}}`→`}`.
std::string decodeStringLiteral(std::string_view raw);

} // namespace saqut::frontend
