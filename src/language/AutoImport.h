// Names that are not imported yet: the completion offers them, the quick fix imports them and the
// diagnostics say where they are. All three ask for the same candidates.
#pragma once

#include "driver/ImportHint.h"
#include "frontend/SyntaxTree.h"
#include "language/Analysis.h"
#include "language/ImportEdit.h"
#include "language/ProjectIndex.h"

#include <optional>
#include <string>
#include <vector>

namespace saqut::language {

struct ImportCandidate {
    ImportTarget target;
    const driver::ModuleName *declared = nullptr; // valid until the index is asked again
};

// Every top level name of the standard modules and of the project's files, exported or not, as
// the file at `path` would import it.
std::vector<ImportCandidate> importCandidates(ProjectIndex &index, DocumentStore &documents,
                                              const std::string &path);

// Adds the exported names that fit `slot` and are not in scope to `list`, behind its entries.
// True when not all of them fit in: the editor must ask again as the word grows.
bool addAutoImports(std::vector<Completion> &list, const frontend::SourceFile &file, size_t offset,
                    CompletionSlot slot, const std::vector<ImportCandidate> &candidates);

// The `hint:` lines of one checked program. The index is read once, at the first diagnostic that
// needs it, however many follow.
class ImportHints {
  public:
    ImportHints(ProjectIndex &index, DocumentStore &documents)
        : index_(index), documents_(documents) {}

    // For an undefined name or unknown type in `file`; empty when nothing is known.
    std::string hint(const frontend::Diagnostic &diagnostic, const frontend::SourceFile &file);

  private:
    ProjectIndex &index_;
    DocumentStore &documents_;
    const frontend::SourceFile *file_ = nullptr; // the file `candidates_` and `tree_` belong to
    std::vector<ImportCandidate> candidates_;
    std::optional<frontend::SyntaxTree> tree_;
};

} // namespace saqut::language
