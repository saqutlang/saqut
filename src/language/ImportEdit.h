// The text changes that import one name into a file: into the `{ }` of an import of the same
// module, else a new line behind the last import, else behind the file's leading comments. The
// completion and the quick fix both use it.
#pragma once

#include "language/Analysis.h"

#include <string>
#include <vector>

namespace saqut::language {

struct ImportTarget {
    std::string name;
    std::string path; // as written in an import: "fs", "lib/json.sqt"
    std::string key;  // the file's canonical path; empty for a standard module
};

std::vector<TextChange> importChanges(const frontend::SourceFile &file, const ImportTarget &target);

} // namespace saqut::language
