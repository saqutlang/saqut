// DiagnosticSink and the text format (issue #311 step 1).
#include "frontend/Diagnostic.h"

#include "frontend/FrontendMutation.h"
#include "frontend/SourceFile.h"
#include "support/CompilerMutation.h"

#include <algorithm>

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
        return "error";
    case Severity::Warning:
        return "warning";
    case Severity::Note:
        return "note";
    }
    return "error";
}

void DiagnosticSink::report(Diagnostic diagnostic) {
    bool isError = diagnostic.severity == Severity::Error;
    // every error counts, whether or not there is room to show it
    if (isError && (!full_ || compilerMutation() != 621)) // mutation 621: stops at the limit
        ++errorCount_;
    if (full_)
        return;
    // Mutation 8: the limit allows one diagnostic too many.
    size_t effectiveLimit = frontendMutation() == 8 ? limit_ + 1 : limit_;
    // mutation 575: a warning over the limit is kept
    bool isWarning = diagnostic.severity == Severity::Warning && compilerMutation() != 575;
    if (diagnostics_.size() < effectiveLimit ||
        (diagnostic.severity == Severity::Warning && compilerMutation() == 575)) {
        diagnostics_.push_back(std::move(diagnostic));
        return;
    }
    // A warning never takes the place of an error: at the limit it is left out, and an error
    // pushes the last warning out.
    if (isWarning && compilerMutation() != 622) // mutation 622: a warning fills the sink
        return;
    if (isError && compilerMutation() != 620) { // mutation 620: warnings keep their places
        auto warning =
            std::find_if(diagnostics_.rbegin(), diagnostics_.rend(), [](const Diagnostic &shown) {
                return shown.severity == Severity::Warning;
            });
        if (warning != diagnostics_.rend()) {
            diagnostics_.erase(std::next(warning).base());
            diagnostics_.push_back(std::move(diagnostic));
            return;
        }
    }
    full_ = true;
    Diagnostic note;
    note.severity = Severity::Note;
    note.code = DiagnosticCode::TooManyErrors;
    note.span = diagnostic.span;
    note.message =
        "too many errors; further diagnostics are not shown (limit " + std::to_string(limit_) + ")";
    diagnostics_.push_back(std::move(note));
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
        text += "\n  hint: " + diagnostic.suggestion;
    return text;
}

} // namespace saqut::frontend
