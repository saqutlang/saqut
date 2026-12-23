// Which checker diagnostics follow from a syntax error. Name errors are dropped in the whole file
// (a broken spot can swallow declarations) and in files that import it; any other error only in
// the broken top-level declaration.
#include "compiler/EditorDiagnostics.h"
#include "support/CompilerMutation.h"

#include <unordered_set>

namespace saqut::compiler {

namespace {

using frontend::Diagnostic;
using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::Severity;
using frontend::SourceSpan;

bool isNameError(DiagnosticCode code) {
    return code == DiagnosticCode::UndefinedName || code == DiagnosticCode::UndefinedFunction ||
           code == DiagnosticCode::InvalidImport || code == DiagnosticCode::TopLevelCode;
}

// Files with a syntax error, and the files that import one of them.
std::unordered_set<uint32_t> unreliableFiles(const SourceSet &sources,
                                             const std::unordered_set<uint32_t> &broken) {
    std::unordered_set<uint32_t> result = broken;
    for (size_t i = 0; i < sources.modules.size(); ++i)
        for (const auto &[node, target] : sources.modules[i].imports)
            if (broken.count(static_cast<uint32_t>(target)) != 0)
                result.insert(static_cast<uint32_t>(i));
    return result;
}

// The top-level declaration around `span` holds a syntax error.
bool inBrokenItem(const SourceSet &sources, const SourceSpan &span,
                  const std::vector<SourceSpan> &errors) {
    if (span.file >= sources.modules.size())
        return false;
    const auto &items = sources.modules[span.file].unit->children;
    for (size_t i = 0; i < items.size(); ++i) {
        if (span.begin < items[i]->span.begin || span.begin > items[i]->span.end)
            continue;
        // an error reported at the first token after the item still belongs to it
        size_t end = i + 1 < items.size() ? items[i + 1]->span.begin : SIZE_MAX;
        for (const SourceSpan &error : errors)
            if (error.file == span.file && error.begin >= items[i]->span.begin &&
                error.begin <= end)
                return true;
    }
    return false;
}

} // namespace

frontend::DiagnosticSink withoutFollowUps(const SourceSet &sources,
                                          const frontend::DiagnosticSink &all, size_t loading) {
    const std::vector<Diagnostic> &list = all.diagnostics();
    std::unordered_set<uint32_t> broken;
    std::vector<SourceSpan> errors;
    std::vector<bool> fromLoading(list.size(), false);
    size_t seen = 0;
    for (size_t i = 0; i < list.size() && seen < loading; ++i) {
        // mutation 623: a warning of loading counts as a syntax error
        if (list[i].severity != Severity::Error && compilerMutation() != 623)
            continue;
        ++seen;
        fromLoading[i] = true;
        if (list[i].code != DiagnosticCode::InvalidImport) {
            broken.insert(list[i].span.file);
            errors.push_back(list[i].span);
        }
    }
    std::unordered_set<uint32_t> unreliable = unreliableFiles(sources, broken);
    frontend::DiagnosticSink result(all.limit());
    for (size_t i = 0; i < list.size(); ++i) {
        const Diagnostic &d = list[i];
        bool followUp = d.severity == Severity::Error && !fromLoading[i] && !errors.empty() &&
                        ((isNameError(d.code) && unreliable.count(d.span.file) != 0) ||
                         inBrokenItem(sources, d.span, errors));
        if (!followUp || compilerMutation() == 281) // mutation 281: follow-ups stay
            result.report(d);
    }
    return result;
}

} // namespace saqut::compiler
