// Warnings are collected apart from the errors (Warnings.h): reported straight into the sink they
// would count towards its limit and could push a later error out.
#include "compiler/Warnings.h"
#include "support/CompilerMutation.h"

#include <algorithm>

namespace saqut::compiler {

using frontend::Diagnostic;

frontend::DiagnosticSink withWarnings(const frontend::DiagnosticSink &diagnostics,
                                      std::vector<Diagnostic> warnings) {
    if (diagnostics.full())
        return diagnostics;
    auto before = [](const Diagnostic &a, const Diagnostic &b) {
        return a.span.begin < b.span.begin;
    };
    auto same = [](const Diagnostic &a, const Diagnostic &b) {
        return a.span.begin == b.span.begin && a.code == b.code;
    };
    // a body may be checked more than once
    std::stable_sort(warnings.begin(), warnings.end(), before);
    warnings.erase(std::unique(warnings.begin(), warnings.end(), same), warnings.end());
    size_t room = diagnostics.limit() - diagnostics.diagnostics().size();
    if (warnings.size() > room && compilerMutation() != 575) // mutation 575: the limit is overrun
        warnings.erase(warnings.begin() + static_cast<std::ptrdiff_t>(room), warnings.end());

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
