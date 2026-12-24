// Diagnostic skeleton: severity, stable code, location, message and an optional hint.
// DiagnosticSink collects diagnostics and stops at its limit. The lexer, the parser and the LSP
// share this carrier (issue #311 step 1).
#pragma once

#include "frontend/SourceSpan.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace saqut::frontend {

class SourceFile;

enum class Severity { Error, Warning, Note };

enum class DiagnosticCode {
#define DIAGNOSTIC_CODE(name) name,
#include "frontend/DiagnosticCodes.def"
#undef DIAGNOSTIC_CODE
};

std::string_view diagnosticCodeName(DiagnosticCode code);
std::string_view severityName(Severity severity);

struct Diagnostic {
    Severity severity = Severity::Error;
    DiagnosticCode code = DiagnosticCode::InvalidUtf8;
    SourceSpan span;
    std::string message;
    std::string suggestion; // empty: no hint
    // A replacement an editor can apply; an empty text means there is none.
    SourceSpan fixSpan = {};
    std::string fixText = {};
};

class DiagnosticSink {
  public:
    static constexpr size_t kDefaultLimit = 100;

    explicit DiagnosticSink(size_t limit = kDefaultLimit) : limit_(limit) {}

    // At the limit a warning is left out and an error replaces the last warning shown. When the
    // limit is full of errors one "too many errors" note is added; everything after it is
    // dropped.
    void report(Diagnostic diagnostic);
    void error(DiagnosticCode code, SourceSpan span, std::string message,
               std::string suggestion = {});
    void warning(DiagnosticCode code, SourceSpan span, std::string message,
                 std::string suggestion = {});

    const std::vector<Diagnostic> &diagnostics() const { return diagnostics_; }
    // Every reported error, shown or not.
    size_t errorCount() const { return errorCount_; }
    bool full() const { return full_; }
    size_t limit() const { return limit_; }

  private:
    size_t limit_;
    size_t errorCount_ = 0;
    bool full_ = false;
    std::vector<Diagnostic> diagnostics_;
};

// `file:line:column: error|warning|note: message [CODE]`; a hint adds a second line `  hint: ...`.
std::string formatDiagnostic(const Diagnostic &diagnostic, const SourceFile &file);

} // namespace saqut::frontend
