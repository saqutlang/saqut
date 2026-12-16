// Helpers for lexer tests: keeps the source + diagnostics + token stream together (token text
// views the SourceFile, so the file lives on the heap).
#pragma once

#include "frontend/Diagnostic.h"
#include "frontend/Lexer.h"
#include "frontend/SourceFile.h"

#include <memory>
#include <string>
#include <vector>

namespace saqut::frontend::testing {

struct Lexed {
    std::unique_ptr<SourceFile> file;
    DiagnosticSink sink;
    std::vector<Token> tokens;

    // Tokens without trivia and EndOfFile.
    std::vector<Token> significant() const {
        std::vector<Token> result;
        for (const Token &token : tokens)
            if (!token.isTrivia() && token.kind != TokenKind::EndOfFile)
                result.push_back(token);
        return result;
    }
    // The "Let Identifier Equal" form: a readable comparison for tests.
    std::string kinds(bool withTrivia = false) const {
        std::string text;
        for (const Token &token : tokens) {
            if (token.kind == TokenKind::EndOfFile || (!withTrivia && token.isTrivia()))
                continue;
            text += (text.empty() ? "" : " ") + std::string(tokenKindName(token.kind));
        }
        return text;
    }
    std::string codes() const {
        std::string text;
        for (const Diagnostic &diagnostic : sink.diagnostics())
            text += (text.empty() ? "" : " ") + std::string(diagnosticCodeName(diagnostic.code));
        return text;
    }
    std::string joined() const {
        std::string text;
        for (const Token &token : tokens)
            text += token.text;
        return text;
    }
};

inline Lexed lex(const std::string &source) {
    Lexed result;
    result.file = std::make_unique<SourceFile>(SourceFile::load("t.sqt", source, result.sink));
    // Load diagnostics (invalid UTF-8/NUL) are counted separately in tests; to separate lexer
    // diagnostics is not cleared.
    result.tokens = lexAll(*result.file, result.sink);
    return result;
}

} // namespace saqut::frontend::testing
