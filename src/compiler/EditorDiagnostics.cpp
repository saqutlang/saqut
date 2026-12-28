// Which checker diagnostics follow from a syntax error. Name errors are dropped in the whole file
// (a broken spot can swallow declarations) and in files that import it; any other error only in
// the broken top-level declaration. The names of an import that could not be loaded are not
// reported again where they are used.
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
           code == DiagnosticCode::UndefinedType || code == DiagnosticCode::InvalidImport ||
           code == DiagnosticCode::TopLevelCode;
}

// The names a file asks of an import that could not be loaded.
std::vector<std::unordered_set<std::string>> unloadedNames(const SourceSet &sources) {
    std::vector<std::unordered_set<std::string>> result(sources.modules.size());
    for (size_t i = 0; i < sources.modules.size(); ++i) {
        const auto &module = sources.modules[i];
        for (const frontend::SyntaxNode *item : module.unit->children) {
            if (item->kind != NodeKind::Import || module.imports.count(item) != 0)
                continue;
            for (const frontend::SyntaxNode *specifier : item->children) {
                if (specifier->kind != NodeKind::ImportSpecifier)
                    continue;
                result[i].insert(std::string(specifier->children.empty()
                                                 ? specifier->text
                                                 : specifier->children.front()->text));
            }
        }
    }
    return result;
}

// An error about a name that only the missing module would have declared.
bool namesAnyOf(const Diagnostic &diagnostic, const std::unordered_set<std::string> &names) {
    size_t open = diagnostic.message.find('`');
    size_t close = open == std::string::npos ? open : diagnostic.message.find('`', open + 1);
    return close != std::string::npos &&
           names.count(diagnostic.message.substr(open + 1, close - open - 1)) != 0;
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
    std::vector<std::unordered_set<std::string>> unloaded = unloadedNames(sources);
    frontend::DiagnosticSink result(all.limit());
    for (size_t i = 0; i < list.size(); ++i) {
        const Diagnostic &d = list[i];
        bool followUp = d.severity == Severity::Error && !fromLoading[i] && !errors.empty() &&
                        ((isNameError(d.code) && unreliable.count(d.span.file) != 0) ||
                         inBrokenItem(sources, d.span, errors));
        followUp =
            followUp || (d.severity == Severity::Error && !fromLoading[i] && isNameError(d.code) &&
                         d.span.file < unloaded.size() && namesAnyOf(d, unloaded[d.span.file]));
        if (!followUp || compilerMutation() == 281) // mutation 281: follow-ups stay
            result.report(d);
    }
    return result;
}

} // namespace saqut::compiler
