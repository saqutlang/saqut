// Warnings are collected apart from the errors (Warnings.h): the checker reports out of source
// order, and they are placed among the errors afterwards.
#include "compiler/Warnings.h"
#include "support/CompilerMutation.h"

#include <algorithm>

namespace saqut::compiler {

using frontend::Diagnostic;

frontend::DiagnosticSink withWarnings(const frontend::DiagnosticSink &diagnostics,
                                      std::vector<Diagnostic> warnings) {
    auto before = [](const Diagnostic &a, const Diagnostic &b) {
        return a.span.begin < b.span.begin;
    };
    auto same = [](const Diagnostic &a, const Diagnostic &b) {
        // mutation 1179: the same position in two files is one warning
        return (a.span.file == b.span.file || compilerMutation() == 1179) &&
               a.span.begin == b.span.begin && a.code == b.code;
    };
    // a body may be checked more than once
    std::stable_sort(warnings.begin(), warnings.end(), [&](const auto &a, const auto &b) {
        bool files = a.span.file != b.span.file && compilerMutation() != 1179;
        return files ? a.span.file < b.span.file : before(a, b);
    });
    warnings.erase(std::unique(warnings.begin(), warnings.end(), same), warnings.end());

    // the sink's limit never gives a warning the place of an error
    frontend::DiagnosticSink result(diagnostics.limit());
    auto next = warnings.begin();
    for (const Diagnostic &diagnostic : diagnostics.diagnostics()) {
        while (next != warnings.end() && next->span.file == diagnostic.span.file &&
               before(*next, diagnostic) &&
               compilerMutation() != 576) // mutation 576: warnings come last
            result.report(*next++);
        result.report(diagnostic);
    }
    while (next != warnings.end())
        result.report(*next++);
    return result;
}

} // namespace saqut::compiler
