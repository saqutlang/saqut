// DiagnosticSink ve metin biçimi (issue #311 adım 1).
#include "frontend/Diagnostic.h"

#include "frontend/FrontendMutation.h"
#include "frontend/SourceFile.h"

namespace saqut::frontend {

std::string_view diagnosticCodeName(DiagnosticCode code) {
    switch (code) {
#define DIAGNOSTIC_CODE(name)                                                                      \
    case DiagnosticCode::name:                                                                     \
        return #name;
#include "frontend/DiagnosticCodes.def"
#undef DIAGNOSTIC_CODE
    }
    return "Unknown";
}

std::string_view severityName(Severity severity) {
    switch (severity) {
    case Severity::Error:
        return "hata";
    case Severity::Warning:
        return "uyarı";
    case Severity::Note:
        return "not";
    }
    return "hata";
}

void DiagnosticSink::report(Diagnostic diagnostic) {
    if (full_)
        return;
    // Mutasyon 8: sınır bir fazla tanıya izin verir.
    size_t effectiveLimit = frontendMutation() == 8 ? limit_ + 1 : limit_;
    if (diagnostics_.size() >= effectiveLimit) {
        full_ = true;
        Diagnostic note;
        note.severity = Severity::Note;
        note.code = DiagnosticCode::TooManyErrors;
        note.span = diagnostic.span;
        note.message =
            "çok fazla hata; sonrası gösterilmiyor (sınır " + std::to_string(limit_) + ")";
        diagnostics_.push_back(std::move(note));
        return;
    }
    if (diagnostic.severity == Severity::Error)
        ++errorCount_;
    diagnostics_.push_back(std::move(diagnostic));
}

void DiagnosticSink::error(DiagnosticCode code, SourceSpan span, std::string message,
                           std::string suggestion) {
    report({Severity::Error, code, span, std::move(message), std::move(suggestion)});
}

void DiagnosticSink::warning(DiagnosticCode code, SourceSpan span, std::string message,
                             std::string suggestion) {
    report({Severity::Warning, code, span, std::move(message), std::move(suggestion)});
}

std::string formatDiagnostic(const Diagnostic &diagnostic, const SourceFile &file) {
    LineColumn position = file.lineColumn(diagnostic.span.begin);
    std::string text = file.name() + ":" + std::to_string(position.line) + ":" +
                       std::to_string(position.column) + ": ";
    text += severityName(diagnostic.severity);
    text += ": " + diagnostic.message + " [";
    text += diagnosticCodeName(diagnostic.code);
    text += "]";
    if (!diagnostic.suggestion.empty())
        text += "\n  öneri: " + diagnostic.suggestion;
    return text;
}

} // namespace saqut::frontend
