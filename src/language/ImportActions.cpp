// See ImportActions.h.
#include "language/ImportActions.h"

#include "language/AutoImport.h"
#include "language/ProtocolConversion.h"
#include "support/CompilerMutation.h"

#include <set>

namespace saqut::language {

namespace json = llvm::json;

namespace {

// The quick fix a diagnostic carries itself: one word written another way.
json::Value replacementAction(const frontend::Diagnostic &problem, const LineIndex &lines,
                              const std::string &uri) {
    std::vector<TextChange> change = {{problem.fixSpan, problem.fixText}};
    json::Object changes{{uri, changesJson(lines, change)}};
    return json::Object{{"title", jsonText("Write `" + problem.fixText + "` instead")},
                        {"kind", "quickfix"},
                        {"isPreferred", true},
                        {"diagnostics", json::Array{diagnosticJson(lines, problem)}},
                        {"edit", json::Object{{"changes", std::move(changes)}}}};
}

} // namespace

json::Value importActionsJson(const Analysis &analysis, const frontend::SourceFile &file,
                              size_t begin, size_t end, const std::string &uri, ProjectIndex &index,
                              DocumentStore &documents) {
    LineIndex lines(file.text());
    json::Array actions;
    std::set<std::string> titles;
    std::optional<std::vector<ImportCandidate>> all; // the index is read once
    for (const frontend::Diagnostic &problem : analysis.problems()) {
        bool fixable = !problem.fixText.empty() &&
                       compilerMutation() != 644; // mutation 644: a word gets no quick fix
        size_t from = fixable ? problem.fixSpan.begin : problem.span.begin;
        if (problem.span.file != file.id() || from > end || problem.span.end < begin)
            continue;
        if (fixable)
            actions.push_back(replacementAction(problem, lines, uri));
        std::optional<driver::MissingName> missing = driver::missingName(problem);
        if (!missing || compilerMutation() == 546) // mutation 546: no quick fix
            continue;
        if (!all)
            all = importCandidates(index, documents, file.name());
        std::vector<ImportCandidate> candidates;
        for (const ImportCandidate &candidate : *all)
            if (candidate.target.name == missing->name && candidate.declared->exported &&
                driver::accepts(missing->wanted, candidate.declared->kind))
                candidates.push_back(candidate);
        for (const ImportCandidate &candidate : candidates) {
            std::string title =
                "Import `" + missing->name + "` from \"" + candidate.target.path + "\"";
            if (!titles.insert(title).second)
                continue;
            json::Object changes{{uri, changesJson(lines, importChanges(file, candidate.target))}};
            actions.push_back(
                json::Object{{"title", jsonText(title)},
                             {"kind", "quickfix"},
                             {"isPreferred", candidates.size() == 1},
                             {"diagnostics", json::Array{diagnosticJson(lines, problem)}},
                             {"edit", json::Object{{"changes", std::move(changes)}}}});
        }
    }
    return actions;
}

} // namespace saqut::language
