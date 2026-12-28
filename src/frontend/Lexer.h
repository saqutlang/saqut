// Lexer: turns the source into a lossless token stream (whitespace and comments are trivia tokens).
// It does not stop on bad input: an invalid lexeme becomes TokenKind::Error, the diagnostic goes to
// the sink, every call advances at least 1 byte. Issue #311 step 2; spelling rules are in #309
// rounds 1-4.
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

    // Next token (trivia included). At the end of the file it keeps returning EndOfFile.
    Token next();
    // Infinite-loop guard counter: grows when a token was returned without advancing (must never
    // happen; the tests expect 0).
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
    std::string_view methodAfterPoint() const;
    Token lexString();
    // lexString helpers (LexerString.cpp)
    bool scanEscape();
    bool scanBrace(char brace);

    const SourceFile &file_;
    std::string_view text_;
    DiagnosticSink &sink_;
    size_t position_ = 0;
    bool newlineSeen_ = false;
    size_t guardTrips_ = 0;
};

// The whole stream (trivia and the trailing EndOfFile included).
std::vector<Token> lexAll(const SourceFile &file, DiagnosticSink &sink);
// The stream without its trivia, as a parser reads it.
std::vector<Token> lexSignificant(const SourceFile &file, DiagnosticSink &sink);

// Decoded value of a valid StringLiteral token text (quotes included): escapes are expanded,
// `{{`→`{`, `}}`→`}`.
std::string decodeStringLiteral(std::string_view raw);

} // namespace saqut::frontend
