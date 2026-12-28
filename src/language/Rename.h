// `textDocument/prepareRename` and `textDocument/rename`: which places of the workspace write one
// declaration, and whether the program means the same once they are rewritten. Nothing here knows
// the protocol (DECISIONS.md K-136); positions are byte ranges.
#pragma once

#include "language/Analysis.h"
#include "language/ProjectIndex.h"

#include <map>
#include <string>
#include <vector>

namespace saqut::language {

// The name under the cursor, when it can be renamed; `refusal` says why not.
struct RenameTarget {
    std::string refusal;
    frontend::SourceSpan span;
    std::string name;
};

struct RenameRange {
    size_t begin = 0;
    size_t end = 0;
};

struct RenamedFile {
    std::string text; // as it was read, to turn the ranges into positions
    std::vector<RenameRange> ranges;
};

struct RenameAnswer {
    std::string refusal;                      // not empty: nothing may be changed
    std::map<std::string, RenamedFile> files; // by canonical path
};

RenameTarget renameTargetAt(const Analysis &analysis, const frontend::SourceFile &file,
                            size_t offset);

// The edit is checked before it is answered: every file is analyzed again with the new name, and
// the answer is refused unless no error appears and every written name still means what it did.
RenameAnswer renameAt(const Analysis &analysis, const frontend::SourceFile &file, size_t offset,
                      const std::string &newName, ProjectIndex &project, DocumentStore &documents);

} // namespace saqut::language
