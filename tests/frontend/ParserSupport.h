// Ayrıştırıcı testleri için yardımcılar: kaynaktan ağaç şekli ve tanı kodu dizgesi.
#pragma once

#include "LexerSupport.h"
#include "frontend/Parser.h"

#include <memory>
#include <string>

namespace saqut::frontend::testing {

struct Parsed {
    std::unique_ptr<SourceFile> file;
    DiagnosticSink sink;
    SyntaxTree tree;

    std::string shape() const { return dumpSyntaxTreeCompact(*tree.root); }
    std::string codes() const {
        std::string text;
        for (const Diagnostic &diagnostic : sink.diagnostics())
            text += (text.empty() ? "" : " ") + std::string(diagnosticCodeName(diagnostic.code));
        return text;
    }
    size_t count(NodeKind kind) const {
        size_t total = 0;
        for (const SyntaxNode *node : collectNodes(*tree.root))
            total += node->kind == kind ? 1 : 0;
        return total;
    }
};

inline Parsed parseUnit(const std::string &source) {
    Parsed parsed;
    parsed.file = std::make_unique<SourceFile>(SourceFile::load("t.sqt", source, parsed.sink));
    parsed.tree = parseSourceUnit(*parsed.file, parsed.sink);
    return parsed;
}

inline Parsed parseExpressionText(const std::string &source) {
    Parsed parsed;
    parsed.file = std::make_unique<SourceFile>(SourceFile::load("t.sqt", source, parsed.sink));
    parsed.tree = parseSingleExpression(*parsed.file, parsed.sink);
    return parsed;
}

} // namespace saqut::frontend::testing
