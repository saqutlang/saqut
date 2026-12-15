// Tanı iskeleti: şiddet, kararlı kod, konum, Türkçe mesaj ve isteğe bağlı öneri. DiagnosticSink
// tanıları toplar ve sınırı aşınca durur. Lexer, ayrıştırıcı ve LSP aynı taşıyıcıyı kullanır (issue
// #311 adım 1).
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
    std::string suggestion; // boşsa öneri yok
};

class DiagnosticSink {
  public:
    static constexpr size_t kDefaultLimit = 100;

    explicit DiagnosticSink(size_t limit = kDefaultLimit) : limit_(limit) {}

    // Sınır dolduysa bir kez "çok fazla hata" notu eklenir, sonrası yutulur.
    void report(Diagnostic diagnostic);
    void error(DiagnosticCode code, SourceSpan span, std::string message,
               std::string suggestion = {});
    void warning(DiagnosticCode code, SourceSpan span, std::string message,
                 std::string suggestion = {});

    const std::vector<Diagnostic> &diagnostics() const { return diagnostics_; }
    size_t errorCount() const { return errorCount_; }
    bool full() const { return full_; }
    size_t limit() const { return limit_; }

  private:
    size_t limit_;
    size_t errorCount_ = 0;
    bool full_ = false;
    std::vector<Diagnostic> diagnostics_;
};

// `dosya:satır:sütun: hata|uyarı|not: mesaj [KOD]`; öneri varsa ikinci satır `  öneri: ...`.
std::string formatDiagnostic(const Diagnostic &diagnostic, const SourceFile &file);

} // namespace saqut::frontend
