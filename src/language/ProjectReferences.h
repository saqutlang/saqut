// The uses of a name in the whole project. One check sees a file and what it imports; the files
// that import the declaring one are found in the project's folders and checked too.
#pragma once

#include "language/Analysis.h"
#include "language/DocumentStore.h"
#include "language/ProjectIndex.h"

#include <memory>
#include <vector>

namespace saqut::language {

struct References {
    std::vector<Location> uses; // the declaration first
    // the further checks some of `uses` point into
    std::vector<std::unique_ptr<Analysis>> checks;
};

References projectReferences(const Analysis &analysis, const frontend::SourceFile &file,
                             size_t offset, ProjectIndex &project, DocumentStore &documents);

} // namespace saqut::language
