// Lexer testleri için yardımcılar: kaynak + tanı + token akışını bir arada tutar (token metni
// SourceFile'a baktığından dosya yığında tutulur).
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

    // Trivia ve EndOfFile hariç token'lar.
    std::vector<Token> significant() const {
        std::vector<Token> result;
        for (const Token &token : tokens)
            if (!token.isTrivia() && token.kind != TokenKind::EndOfFile)
                result.push_back(token);
        return result;
    }
    // "Let Identifier Equal" biçimi: testlerde okunur karşılaştırma için.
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
    // Yükleme tanıları (geçersiz UTF-8/NUL) testlerde ayrıca sayılır; lexer tanılarını ayırmak için
    // temizlenmez.
    result.tokens = lexAll(*result.file, result.sink);
    return result;
}

} // namespace saqut::frontend::testing
