// Token and diagnostics dumps (issue #311 step 7).
#include "frontend/Dump.h"

#include "frontend/FrontendMutation.h"
#include "frontend/Lexer.h"

namespace saqut::frontend {

std::string escapeDumpText(std::string_view text) {
    std::string escaped = "\"";
    for (char c : text) {
        if (c == '"' || c == '\\') {
            escaped += '\\';
            escaped += c;
        } else if (c == '\n') {
            escaped += "\\n";
        } else if (c == '\r') {
            escaped += "\\r";
        } else if (c == '\t') {
            escaped += "\\t";
        } else {
            escaped += c;
        }
    }
    return escaped + "\"";
}

std::string dumpTokens(const SourceFile &file) {
    DiagnosticSink scratch;
    std::string out;
    for (const Token &token : lexAll(file, scratch)) {
        if (token.isTrivia())
            continue;
        LineColumn at = file.lineColumn(token.span.begin);
        out += std::to_string(at.line) + ":" + std::to_string(at.column) + " " +
               std::string(tokenKindName(token.kind)) + " " + escapeDumpText(token.text) + "\n";
    }
    return out;
}

std::string dumpDiagnostics(const DiagnosticSink &sink, const SourceFile &file) {
    std::string out;
    for (const Diagnostic &diagnostic : sink.diagnostics()) {
        LineColumn at = file.lineColumn(diagnostic.span.begin);
        out += std::to_string(at.line) + ":" + std::to_string(at.column) + " " +
               std::string(severityName(diagnostic.severity)) + " " +
               std::string(diagnosticCodeName(diagnostic.code)) + " " + diagnostic.message + "\n";
        if (!diagnostic.suggestion.empty() && frontendMutation() != 54) // mutation 54
            out += "  hint: " + diagnostic.suggestion + "\n";
    }
    return out;
}

} // namespace saqut::frontend
