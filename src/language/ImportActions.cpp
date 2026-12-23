// See ImportActions.h.
#include "language/ImportActions.h"

#include "language/AutoImport.h"
#include "language/ProtocolConversion.h"
#include "support/CompilerMutation.h"

#include <set>

namespace saqut::language {

namespace json = llvm::json;

json::Value importActionsJson(const Analysis &analysis, const frontend::SourceFile &file,
                              size_t begin, size_t end, const std::string &uri, ProjectIndex &index,
                              DocumentStore &documents) {
    LineIndex lines(file.text());
    json::Array actions;
    std::set<std::string> titles;
    std::optional<std::vector<ImportCandidate>> all; // the index is read once
    for (const frontend::Diagnostic &problem : analysis.problems()) {
        if (problem.span.file != file.id() || problem.span.begin > end || problem.span.end < begin)
            continue;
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
